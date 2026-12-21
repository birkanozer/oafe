#pragma once

#include <cstddef>
#include <cstdint>

#include "BridgeConfig.hpp"
#include "core/ReplyShape.hpp"

// Shares the one Robin serial link between the bridge and its clients (design section 6): one command in flight,
// a STOP written at once (R20), round-robin across clients, the bridge only when no client command can go, target hold,
// reply routed to the sender only. Each client gets one reply per reply-bearing command, in submission order (R16); the
// exceptions are a command the Robin never answered within kReplyCapMs: it gets none; and a client that overflows its
// ring, which is kicked (R18) and so is owed nothing.
// Single-threaded: call everything from the same loop, tick() every pass, and never pass tick() or onRobinBytes() a
// clock older than one passed before (an old stamp wraps the timers and gives a reply up at once).
namespace bridge
{
using ClientId = uint8_t;  // 0 = bridge itself, 1..4 clients

struct RobinPort
{
    virtual void write(const char *p, size_t n) = 0;
};

struct ClientSink
{
    virtual void reply(ClientId c, const char *p, size_t n) = 0;
    // R18: c sent more than kSlots commands ahead of its replies. The arbiter has already dropped its state (as
    // disconnect()); the transport closes it. Calling disconnect(c) from here is harmless. Commands submitted for c
    // afterwards start a fresh queue, so the transport stops feeding them.
    virtual void kick(ClientId c) = 0;
};

// A command the bridge answers itself instead of the Robin (the focus motor, core/FocusApi). Called from submit():
// the command's effect is immediate, its reply waits for the sender's earlier replies (R16).
struct LocalResponder
{
    // -1: not ours, it goes to the Robin. Else the reply's length written to out (0 = silent); cap >= Arbiter::kCmd.
    virtual int answer(const char *cmd, size_t len, char *out, size_t cap) = 0;
    // Halts the focus: a client sent :Q# (the firmware's onStopAll stops every motor), or a client whose :F+#/:F-# run
    // was going left.
    virtual void stopAll() = 0;
};

class Arbiter
{
  public:
    static constexpr uint8_t kClients = 1 + cfg::kMaxWsClients + cfg::kMaxTcpClients;  // ids 0..4 by default
    // POST /api/stop: a STOP from a page with no socket (net/Http). Only STOPs pass submit() for it (a STOP is handled
    // before the id check), so it counts and reaches the watch as a client's STOP; nothing is ever queued for it.
    static constexpr ClientId kHttpStop = kClients;
    // real commands per client; over -> refused in turn (silent non-motion: kept)
    static constexpr uint8_t kQueue = cfg::kQueue;
    // ponytail: refusals and silent non-motion commands past kQueue wait in the slots above it; a client that submits
    // one more with kSlots waiting is kicked (R18, ClientSink::kick). Raise kSlots if a real client ever pipelines that deep.
    static constexpr uint8_t kSlots = cfg::kSlots;
    static constexpr size_t kCmd    = 31;  // longest command, as the framer
    // ponytail: :SC's long form is ~57 bytes; a longer reply is consumed to its end and dropped. Raise if :XC rows outgrow it.
    static constexpr size_t kReply        = 128;
    static constexpr uint32_t kHoldMs = cfg::kHoldMs;
    // R20: silence never ends a known-shape reply (the Robin reads nothing while it decelerates after :Q#); only this
    // cap does, then the link drains to kSilenceMs of silence.
    // ponytail: 3 s is a guess at the Robin's worst reply time, deceleration included; a reply later than cap + 150 ms
    // lands on the next command. Tune from the spike bench (worst-case reply time, deafness after :Q# at slew speed).
    static constexpr uint32_t kReplyCapMs = cfg::kReplyCapMs;
    // An Unknown ends on '#' or kSilenceMs of silence, capped at kUnknownCapMs while bytes trickle.
    // ponytail: an Unknown sent while the Robin is still deaf from a STOP ends on that silence, and its late reply can
    // land on the next command. Ceiling: Unknowns are rare (the app sends only table commands). Upgrade: refuse Unknowns
    // locally until a later command is answered after a STOP.
    static constexpr uint32_t kUnknownCapMs = cfg::kUnknownCapMs;
    static constexpr uint32_t kSilenceMs    = cfg::kSilenceMs;

    Arbiter(RobinPort &robin, ClientSink &sink) : robin_(robin), sink_(sink) {}
    void setLocal(LocalResponder *local) { local_ = local; }  // before the first submit; nullptr = everything to the Robin
    // Sees every client command (STOPs included, not the bridge's own) at submit, before anything else: the autoguider
    // pauses or stops on a STOP, a GoTo, a park, home, a jog or tracking off (core/Guide guideCmdOf). It may call
    // dropMotionOf().
    using Watch = void (*)(const char *cmd, size_t len);
    void setWatch(Watch w) { watch_ = w; }
    // The controller is in its loader (hw/RobinUpdate owns the UART): every client command is answered here at once with
    // a refusal in its own reply shape ("0", "0#", "1Drive update#" for a GoTo; nothing for silent ones), nothing is
    // queued for the Robin. STOPs are still counted (they end the bridge's own runs) but nothing moves anyway.
    void setOffline(bool off) { offline_ = off; }
    // One controlling phone (core/Prime): a watcher's command other than :Q# and reads (prime::watchCmd) is answered
    // here at once in its own shape ("1Not in control#" for a GoTo, "0#", "0"; nothing for silent ones, a directional
    // :Qx# included), before anything sees it: no watch, no clock flag, no focus, no intervention. Its :Q# keeps every
    // effect.
    void setWatcher(ClientId c, bool watcher)
    {
        if (c != 0 && c < kClients)
            watchMask_ = static_cast<uint8_t>(watcher ? watchMask_ | (1u << c) : watchMask_ & ~(1u << c));
    }
    bool watcher(ClientId c) const { return c < kClients && (watchMask_ & (1u << c)); }
    // The phone behind c (net/Ws: its m12 page id, "" for none or a tool): a phone that reconnected on another slot
    // while its old socket still lingers is the same client for its own AZ/ALT hold run (Z rule below).
    void setIdentity(ClientId c, const char *id);
    bool offline() const { return offline_; }
    // Drops c's queued motion commands as a STOP drops everyone's (R15): the bridge's guide pulses, when guiding ends.
    void dropMotionOf(ClientId c);
    void submit(ClientId c, const char *cmd, size_t len);  // a complete command from a framer
    // Drops c's queue. A jog direction whose :Me/:Mw/:Mn/:Ms# c was the last to send to the Robin (not stopped since by
    // :Qx#, :Qa# or :Q# from anyone) gets its :Qx# written at once, as a STOP; so does an axis whose manual slew
    // (:XSX/:XSY with a speed) c set last, as :Qe# (RA) or :Qn# (DEC); manual mode c armed last (:XSM1#) is left with
    // :XSM0# (tracking back on if it was on before :XSM1#) unless another client still owns a manual slew; an AZ/ALT hold
    // run c started last (:XCR) gets :XSQ<id>#; c's focus
    // run is halted (responder, or :FQ# to the Robin without one). Every end of a client (disconnect, kick, ring
    // overflow) goes through here.
    void disconnect(ClientId c);
    // A transport ending client c from inside a ClientSink callback (e.g. its reply could not be queued): only sets a
    // flag, so it is safe there. Before anything else is sent, c's queue is dropped and its reply in flight discarded,
    // as disconnect() does; the transport must stop feeding c.
    void kicked(ClientId c);
    void onRobinBytes(const uint8_t *p, size_t n, uint32_t nowMs);
    void tick(uint32_t nowMs);  // timeouts, next send
    bool idle() const;          // nothing in flight or queued (bridge polls only then)
    // No client command queued or in flight (the bridge's own polls do not count) and no motion command sent in the
    // last `ms`. Gate for a reboot after an update.
    bool quiet(uint32_t nowMs, uint32_t ms) const;
    bool moved(uint32_t nowMs, uint32_t ms) const;  // a motion command was sent in the last `ms` (quiet's motion half)
    // Counts every STOP a client submits and every motion command (focus aside) a client's turn sends: a solve's or a Centre's
    // snapshot goes stale when it moves. The bridge's own commands and the stops drop() writes do not count.
    uint32_t interventions() const { return interventions_; }
    // A client's :MS# the Drive accepted ("0"; the bridge's own and refused ones do not count): core/Frame GotoWatch
    // tells a GoTo shorter than one :XU# poll from a Sync and from any other move by it.
    uint32_t gotos() const { return gotos_; }
    // A client (not the bridge) submitted :SC, :SL or :SG since boot (or since clearClientClock): the bridge leaves the Robin's clock alone
    // (core/ClockSync).
    bool clientClock() const { return clientClock_; }
    // The Drive reset (ClockSync::observeXu): the clock commands of its old boot no longer count.
    void clearClientClock() { clientClock_ = false; }
    // STOPs submitted so far (any client, any STOP form): the loop compares it to end the bridge's own runs (solve).
    uint32_t stops() const { return stops_; }
    uint32_t driveQ() const { return driveQ_; }  // :Q# written to the Drive (any client and the Link's own; core DriveStops)

  private:
    struct Cmd
    {
        uint8_t len;
        char text[kCmd];
        const char *canned;  // not null: answered with this when it reaches the head, never sent (kOwnText: text is the reply)
    };
    struct Queue
    {
        Cmd items[kSlots];
        uint8_t head  = 0;
        uint8_t count = 0;
    };

    void enqueue(ClientId c, const char *cmd, size_t len, const char *canned);
    void drop(ClientId c);
    void expire(uint32_t now);
    void pump(uint32_t now);
    void flushCanned();
    void settleKicks();
    void dropMotion();
    void expireTarget(ClientId c);
    bool blocked(ClientId c) const;
    void send(ClientId c, uint32_t now);
    void finish(uint32_t now);
    void deliver();
    void drain(uint32_t from);
    void noteStop(const char *cmd, size_t len);
    void noteFocus(ClientId c, const char *cmd, size_t len);

    RobinPort &robin_;
    ClientSink &sink_;
    LocalResponder *local_ = nullptr;
    Watch watch_           = nullptr;
    Queue q_[kClients];
    ClientId rr_ = 0;  // last client (1..4) served
    uint8_t kickedMask_ = 0;  // bit c: kicked() from a callback, not dropped yet
    uint8_t watchMask_  = 0;  // bit c: c is a watcher (setWatcher)
    uint32_t ident_[kClients] = {};  // FNV-1a of c's page id (setIdentity), 0 = none: only c itself is c
    bool same(ClientId a, ClientId b) const
    {
        return a == b || (a != 0 && b != 0 && a < kClients && b < kClients && ident_[a] != 0 && ident_[a] == ident_[b]);
    }
    bool motionSent_    = false;
    bool offline_       = false;
    bool clientClock_   = false;
    // Runs a client leaves behind are stopped (drop): per jog direction (e w n s) the client whose :Mx# went out last,
    // and the client whose :F+#/:F-# runs the focus; 0 = none (the bridge itself never jogs).
    // ponytail: a jog or manual slew ended another way (a GoTo, a limit, the LCD) still has its owner, so that client's
    // later end writes a needless :Qx#; it only stops, never moves.
    ClientId jog_[4]   = {};
    // The client whose non-zero :XSX/:XSY speed set a manual slew of RA / DEC last (0 = none): its end writes :Qe# / :Qn#,
    // which ramps that axis down. A zero speed, :XSM0#, :Qa#, :Q# and :Qe#/:Qw# (:Qn#/:Qs#) from anyone clear it, and so
    // do the moves that always end a manual slew in the firmware (a jog, :hF#, :hP#, :MXr/:MXd).
    ClientId manual_[2] = {};
    // The client whose :XSM1# armed manual mode last (0 = none): :XSM1# stops tracking, so its end writes :XSM0#, which
    // brings tracking back if it was on before :XSM1# (from idle the Drive stays idle; the Robin ignores :XSM0# once a
    // GoTo, home or jog has disarmed it). Cleared by any other :XSM and by the moves that disarm in the
    // firmware (a jog, :hF#, :hP#, :MXr/:MXd). Skipped, and handed over, while another client still owns a manual slew:
    // that client's end writes it.
    ClientId armer_ = 0;
    // The client whose :XCR<id>... started an AZ (0) / ALT (1) hold run last, answered "1#" (0 = none, v0.20; a start with
    // no clear answer is stopped at once; a start still in flight counts for its own client through runCmd_): its end
    // writes the silent
    // :XSQ<id>#, which the Drive takes only while that axis still runs a hold run (a step move or :MAZ/:MAL since then is
    // left alone). :Q# from anyone clears it; :XSQ<id># clears it from its owner or the same phone on another slot (setIdentity;
    // another client's release is dropped, Z rule).
    ClientId run_[2] = {};
    uint8_t runCmd_  = 0;  // the command in flight is an :XCR of AZ (1) / ALT (2): finish() takes its owner on "1#"
    // An :XSQ of that axis held back only by that start in flight (from the run's owner, or with no owner): finish()
    // writes it unless the start answers "1#". Ends with the start, the starter's own release and :Q#.
    bool lostQ_ = false;
    ClientId focusRun_ = 0;
    uint32_t motionMs_  = 0;  // last motion command sent
    uint32_t interventions_ = 0;
    uint32_t gotos_         = 0;
    bool gotoCmd_           = false;  // the command in flight is a client's :MS#
    uint32_t stops_     = 0;
    uint32_t driveQ_    = 0;

    // the command in flight
    bool busy_       = false;
    bool orphan_     = false;  // sender gone: frame the reply to its end, deliver nothing
    bool drain_      = false;  // reply given up (cap): swallow bytes until kSilenceMs of silence
    ClientId owner_  = 0;
    Shape shape_     = Shape::None;
    uint32_t sentMs_ = 0;
    uint32_t lastMs_ = 0;  // send, last byte or drain start: the silence rules count from here
    size_t got_      = 0;  // bytes received; only the first kReply are kept
    uint8_t hashes_  = 0;
    char reply_[kReply];

    // target hold
    bool held_       = false;
    ClientId holder_ = 0;
    uint32_t holdMs_ = 0;  // hold start, moved later by the holder's time in flight (R24)
    uint32_t holdStartMs_ = 0;  // hold start, fixed: the absolute cap counts from here
};
}  // namespace bridge
