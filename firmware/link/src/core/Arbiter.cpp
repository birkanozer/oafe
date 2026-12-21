#include "core/Arbiter.hpp"

#include <cstring>

#include "core/Prime.hpp"

namespace bridge
{
namespace
{
// A local refusal in the command's own reply shape (R16): '#'-terminated for Hash, so a client that reads to '#' does
// not glue it to its next reply. GotoReply callers pass their own "1<msg>#": a bare '0' to :MS reads "slew accepted".
const char *zero(Shape s)
{
    return s == Shape::Hash ? "0#" : "0";
}

// Marks a slot whose own text is the reply (a LocalResponder answer); compared by address only.
const char kOwnText[] = "";

constexpr char kDirs[]    = "ewns";
const char *const kQx[4] = {":Qe#", ":Qw#", ":Qn#", ":Qs#"};

// The jog direction (index in kDirs) of a command as the firmware's Movement parser reads it: the letter right after
// ":M", or after an 'S' it consumed (:MSe# slews east), anything after ignored. -1: not a jog.
int jogDir(const char *cmd, size_t len)
{
    if (len < 3 || cmd[0] != ':' || cmd[1] != 'M')
        return -1;
    size_t i = cmd[2] == 'S' ? 3 : 2;
    if (i >= len)
        return -1;
    const char *d = std::strchr(kDirs, cmd[i]);
    return d && *d ? static_cast<int>(d - kDirs) : -1;
}

// A command the firmware always runs as a positional RA/DEC move, which ends any manual slew (Mount::endManualForMove):
// :hF#, :hP#, :MXr..., :MXd..., :XCM0,... / :XCM1,... (v0.20 move by angle; taken or refused, a well-formed one ends it) (a jog is
// told by jogDir). :MS# may be refused, so it does not count.
// :XCM<0|1>,<size>,<rate># exactly as the firmware's parser takes it (MeadeParserUi.cpp CM leaf: 1..6 digits, signed,
// not 0; rate 0..3): a malformed one never reaches moveByAngle, so the manual slew goes on.
bool angleMoveRaDec(const char *cmd, size_t len)
{
    if (len < 10 || std::memcmp(cmd, ":XCM", 4) != 0 || (cmd[4] != '0' && cmd[4] != '1') || cmd[5] != ',' || cmd[len - 1] != '#')
        return false;
    size_t i = 6 + (cmd[6] == '-');
    size_t n = 0;
    bool nonzero = false;
    for (; i < len && cmd[i] >= '0' && cmd[i] <= '9'; ++i, ++n)
        nonzero |= cmd[i] != '0';
    return n >= 1 && n <= 6 && nonzero && i + 3 == len && cmd[i] == ',' && cmd[i + 1] >= '0' && cmd[i + 1] <= '3';
}

bool endsManualSlew(const char *cmd, size_t len)
{
    if ((len == 4 && (std::memcmp(cmd, ":hF#", 4) == 0 || std::memcmp(cmd, ":hP#", 4) == 0)))
        return true;
    if (angleMoveRaDec(cmd, len))
        return true;
    return len >= 5 && std::memcmp(cmd, ":MX", 3) == 0 && (cmd[3] == 'r' || cmd[3] == 'd');
}

// The axis (0 RA, 1 DEC) a manual-slew speed command sets, :XSXn.nnn# or :XSYn.nnn#; -1: not one. (:XSM0# ends both.)
int manualAxis(const char *cmd, size_t len)
{
    if (len < 4 || std::memcmp(cmd, ":XS", 3) != 0)
        return -1;
    return cmd[3] == 'X' ? 0 : cmd[3] == 'Y' ? 1 : -1;
}

// As core/FocusApi's focusLx reads :F...: 1 a run (:F+#, :F-#, also :Fn+#), 2 a halt (:FQ#, :FnQ#), else 0.
int focusKind(const char *cmd, size_t len)
{
    const size_t end = cmd[len - 1] == '#' ? len - 1 : len;
    if (end < 3 || cmd[0] != ':' || cmd[1] != 'F')
        return 0;
    size_t i = 2;
    if (cmd[i] >= '1' && cmd[i] <= '4')
        ++i;
    if (i >= end)
        return 0;
    return cmd[i] == '+' || cmd[i] == '-' ? 1 : cmd[i] == 'Q' ? 2 : 0;
}

// A client command with a byte outside printable ASCII (the framer drops them; a second net path must not bring one).
// The loader's frames start with 0xA5 (docs/loader-protocol.md): only the bridge's own updater writes them.
bool clean(const char *cmd, size_t len)
{
    if (len == 1 && cmd[0] == 0x06)
        return true;
    for (size_t i = 0; i < len; ++i)
        if (static_cast<uint8_t>(cmd[i]) < 0x20 || static_cast<uint8_t>(cmd[i]) > 0x7E)
            return false;
    return true;
}
}  // namespace

void Arbiter::submit(ClientId c, const char *cmd, size_t len)
{
    if (len == 0 || len > kCmd || (c != 0 && !clean(cmd, len)))
        return;
    // A watcher: :Q# and reads only (prime::watchCmd). Its directional :Qe#/:Qw#/:Qn#/:Qs# is dropped too: it holds no
    // jog of its own, and as STOP class it would end the prime's guiding and drop the prime's queued moves.
    if (watcher(c) && !prime::watchCmd(cmd, len))
    {
        const Shape s = replyShape(cmd, len);  // refused in its own shape, in the client's reply order (R16)
        if (s != Shape::None && s != Shape::Unknown)
            enqueue(c, cmd, len, s == Shape::GotoReply ? "1Not in control#" : zero(s));
        return;
    }
    if (watch_ && c != 0)
        watch_(cmd, len);
    if (isStop(cmd, len))  // any id: a STOP is never refused
    {
        ++stops_;
        dropMotion();  // R15: nothing submitted before it may move after it
        // R20: out at once, even with a reply in flight. The Robin answers strictly in order and a STOP has no reply,
        // so the reply in flight is still framed and goes to its owner.
        robin_.write(cmd, len);
        if (len == 3 && std::memcmp(cmd, ":Q#", 3) == 0)
        {
            ++driveQ_;  // the Drive counts it in :XU# field 19 (core DriveStops)
            if (local_)
                local_->stopAll();
        }
        noteStop(cmd, len);
        if (c != 0)
            ++interventions_;
        return;
    }
    if (c >= kClients)
        return;
    // :XSQ2#/:XSQ4# (the AZ/ALT hold run's stop) is STOP class for its own client, as a jog's :Qe# is: the client's
    // queued motion (its :XCR still waiting here) answers failure and never goes out after it, the stop is written at
    // once (silent, so safe with a reply in flight) and the run is nobody's any more. Other clients' queues stay.
    if (len == 6 && std::memcmp(cmd, ":XSQ", 4) == 0 && (cmd[4] == '2' || cmd[4] == '4') && cmd[5] == '#')
    {
        const int a = cmd[4] == '4';
        dropMotionOf(c);
        // Z: another client's run on the axis (answered, or its start in flight) is not this client's to stop: a late
        // release of an older run (the Drive keys :XSQ on the axis, not the owner) leaves it. Its own queue still drops.
        // Its own start in flight goes over any older run: its release always goes out.
        // The same phone on another slot (a reconnect while its old socket lingers: setIdentity) counts as its own.
        const bool ownStart   = busy_ && same(owner_, c) && runCmd_ == a + 1;
        const bool otherStart = busy_ && !drain_ && !same(owner_, c) && runCmd_ == a + 1;
        if (!ownStart && ((run_[a] != 0 && !same(run_[a], c)) || otherStart))
        {
            if (otherStart && (run_[a] == 0 || same(run_[a], c)))
                lostQ_ = true;  // held back only by that start: finish() writes it unless the start answers "1#"
            return;
        }
        robin_.write(cmd, len);
        run_[a] = 0;
        if (busy_ && runCmd_ == a + 1)
        {
            runCmd_ = 0;  // a start in flight before it: its "1#" no longer makes the run anybody's
            lostQ_  = false;
        }
        if (c != 0)
            ++interventions_;
        return;
    }
    if (c != 0 && !offline_ && len >= 3 && cmd[1] == 'S' && (cmd[2] == 'C' || cmd[2] == 'L' || cmd[2] == 'G'))
        clientClock_ = true;  // :SC date, :SL time, :SG UTC offset (not :Sg, the longitude)
    if (local_)
    {
        char r[kCmd];
        const int n = local_->answer(cmd, len, r, sizeof(r));
        if (n >= 0)
        {
            noteFocus(c, cmd, len);
            if (n > 0)  // its effect is done; the reply waits its turn like a canned one
                enqueue(c, r, static_cast<size_t>(n) < sizeof(r) ? static_cast<size_t>(n) : sizeof(r), kOwnText);
            return;
        }
    }
    // The controller is in its loader: refused here (the focus above is the bridge's own and still answers).
    if (offline_ && c != 0)
    {
        const Shape s = replyShape(cmd, len);
        if (s != Shape::None && s != Shape::Unknown)
            enqueue(c, cmd, len, s == Shape::GotoReply ? "1Drive update#" : zero(s));
        return;
    }
    // R10: :XN is the bridge's own status channel; a client may not speak on it.
    const bool xn      = c != 0 && len >= 3 && std::memcmp(cmd, ":XN", 3) == 0;
    const char *canned = xn ? zero(replyShape(cmd, len)) : localReply(cmd, len);
    if (!canned)
    {
        uint8_t real   = 0;
        const Queue &q = q_[c];
        for (uint8_t i = 0; i < q.count; ++i)
            real += q.items[(q.head + i) % kSlots].canned == nullptr;
        if (real >= kQueue)
        {
            const Shape s = replyShape(cmd, len);
            if (s == Shape::Unknown || (s == Shape::None && isMotion(cmd, len)))
                return;  // refused, and nothing to answer (an Unknown gets no guessed reply, as in dropMotion)
            // A silent non-motion command (:XSX0# ends a manual slew, :FQ#, :Qa#) is never refused: it takes a slot past
            // kQueue, still bounded by the ring (R18).
            if (s != Shape::None)
                canned = s == Shape::GotoReply ? "1Queue full#" : zero(s);
        }
    }
    enqueue(c, cmd, len, canned);
}

void Arbiter::enqueue(ClientId c, const char *cmd, size_t len, const char *canned)
{
    Queue &q = q_[c];
    if (q.count == kSlots)
    {
        drop(c);  // R18: it would be one reply short for good; state first, so kick() may call disconnect()
        sink_.kick(c);
        return;
    }
    Cmd &slot   = q.items[(q.head + q.count) % kSlots];
    slot.len    = static_cast<uint8_t>(len);
    slot.canned = canned;
    std::memcpy(slot.text, cmd, len);
    ++q.count;
}

void Arbiter::kicked(ClientId c)
{
    if (c < kClients)
        kickedMask_ = static_cast<uint8_t>(kickedMask_ | (1u << c));
}

void Arbiter::settleKicks()
{
    for (ClientId c = 0; kickedMask_ && c < kClients; ++c)
    {
        if (kickedMask_ & (1u << c))
        {
            kickedMask_ = static_cast<uint8_t>(kickedMask_ & ~(1u << c));
            drop(c);
        }
    }
}

bool Arbiter::quiet(uint32_t nowMs, uint32_t ms) const
{
    if (busy_ && owner_ != 0)
        return false;
    for (ClientId c = 1; c < kClients; ++c)
        if (q_[c].count)
            return false;
    return !moved(nowMs, ms);
}

bool Arbiter::moved(uint32_t nowMs, uint32_t ms) const
{
    return motionSent_ && nowMs - motionMs_ < ms;
}

void Arbiter::setIdentity(ClientId c, const char *id)
{
    if (c == 0 || c >= kClients)
        return;
    uint32_t h = 0;
    if (id && id[0])
    {
        h = 2166136261u;
        for (const char *p = id; *p; ++p)
            h = (h ^ static_cast<uint8_t>(*p)) * 16777619u;
        h |= 1;  // never 0: 0 means no id
    }
    ident_[c] = h;
}

void Arbiter::disconnect(ClientId c)
{
    if (c < kClients)
        drop(c);
}

void Arbiter::drop(ClientId c)
{
    if (c != 0)
    {
        for (int d = 0; d < 4; ++d)
            if (jog_[d] == c)
            {
                jog_[d] = 0;
                robin_.write(kQx[d], 4);  // as a STOP (R20): silent, so safe with a reply in flight
            }
        // A manual slew's axis is stopped like a jog's: :Qe#/:Qn# ramp it down (the firmware's manual-slew STOP) and the
        // arrival restores tracking; :XSX0# would halt it dead and leave the mount in manual mode.
        for (int a = 0; a < 2; ++a)
            if (manual_[a] == c)
            {
                manual_[a] = 0;
                robin_.write(kQx[2 * a], 4);
            }
        if (armer_ == c)
        {
            const ClientId other = manual_[0] ? manual_[0] : manual_[1];  // c's own were cleared just above
            armer_               = other;
            if (other == 0)
                robin_.write(":XSM0#", 6);  // silent; after the :Qx# ramps above, it ends them and restarts tracking
        }
        for (int a = 0; a < 2; ++a)
            if (run_[a] == c || (busy_ && owner_ == c && runCmd_ == a + 1))  // also a start whose reply is in flight
            {
                run_[a] = 0;
                robin_.write(a == 0 ? ":XSQ2#" : ":XSQ4#", 6);  // silent (an :XS set): safe with a reply in flight
            }
        if (focusRun_ == c)
        {
            focusRun_ = 0;
            if (local_)
                local_->stopAll();
            else
                robin_.write(":FQ#", 4);  // silent too
        }
    }
    q_[c].count = 0;
    if (held_ && holder_ == c)
        held_ = false;
    if (busy_ && owner_ == c)
        orphan_ = true;  // keep framing its reply so the tail cannot answer the next command
}

void Arbiter::onRobinBytes(const uint8_t *p, size_t n, uint32_t nowMs)
{
    expire(nowMs);
    for (size_t i = 0; i < n; ++i)
    {
        if (!busy_)
            continue;  // R8: nothing in flight, so this is a stray tail; so is anything after a reply in this chunk
        lastMs_ = nowMs;
        if (drain_)
            continue;  // given up: only silence ends it, never the reply's shape
        const char b = static_cast<char>(p[i]);
        if (got_ < kReply)
            reply_[got_] = b;
        ++got_;
        if (b == '#')
            ++hashes_;
        bool done = false;
        switch (shape_)
        {
            case Shape::OneChar:
            case Shape::Ack:
                done = true;
                break;
            case Shape::Hash:
            case Shape::Unknown:
                done = b == '#';
                break;
            case Shape::GotoReply:
                done = (got_ == 1 && b != '1') || b == '#';
                break;
            case Shape::DateReply:
                done = (got_ == 1 && b != '1') || hashes_ == 2;
                break;
            case Shape::None:
                break;
        }
        if (done)
        {
            finish(nowMs);
            deliver();
        }
    }
    pump(nowMs);
}

void Arbiter::tick(uint32_t nowMs)
{
    expire(nowMs);
    pump(nowMs);
}

bool Arbiter::idle() const
{
    if (busy_)
        return false;
    for (const Queue &q : q_)
        if (q.count)
            return false;
    return true;
}

void Arbiter::expire(uint32_t now)
{
    // R24: paused while the holder waits for a reply. Never ended while the holder has a command in flight (another
    // client's :Sr/:Sd would then slip in before its :MS and mix the targets).
    if (held_ && !(busy_ && owner_ == holder_))
    {
        if (now - holdMs_ >= kHoldMs)
            held_ = false;
        else if (now - holdStartMs_ >= kHoldMs + kReplyCapMs)
        {
            // Absolute cap from the hold start, so back-to-back commands in flight cannot hold the target forever. The
            // holder's queued :MS/:CM would slew to a target others may now change: refused, as a STOP drops them.
            held_ = false;
            expireTarget(holder_);
        }
    }
    if (!busy_)
        return;
    if (drain_)
    {
        if (now - lastMs_ >= kSilenceMs)
            finish(now);
        return;
    }
    if (shape_ == Shape::Unknown)
    {
        if (now - lastMs_ >= kSilenceMs)  // its own silence: a normal end, no drain needed
        {
            finish(now);
            deliver();
        }
        else if (now - sentMs_ >= kUnknownCapMs)  // capped while bytes still trickle: deliver what came, then drain
        {
            deliver();
            drain(now);
        }
    }
    else if (now - sentMs_ >= kReplyCapMs)
        drain(now);  // R20: only the cap gives a known reply up, never silence (the Robin is deaf while it decelerates)
}

void Arbiter::pump(uint32_t now)
{
    for (;;)
    {
        settleKicks();  // a client kicked inside deliver() or flushCanned() never gets its next head sent
        flushCanned();
        settleKicks();
        if (busy_)
            return;
        ClientId next = 0;  // every head is a real command now
        for (uint8_t i = 1; i < kClients && !next; ++i)
        {
            const ClientId c = static_cast<ClientId>((rr_ + i - 1) % (kClients - 1) + 1);
            if (q_[c].count && !blocked(c))
                next = c;
        }
        if (next)
            rr_ = next;
        else if (!q_[0].count || blocked(0))
            return;
        send(next, now);
    }
}

// A canned reply goes once the sender's earlier commands are answered: only its own live flight can still be pending.
void Arbiter::flushCanned()
{
    for (ClientId c = 0; c < kClients; ++c)
    {
        Queue &q = q_[c];
        while (q.count && q.items[q.head].canned && !(busy_ && !drain_ && owner_ == c) && !(kickedMask_ & (1u << c)))
        {
            const Cmd &item = q.items[q.head];
            const bool own  = item.canned == kOwnText;
            char r[kCmd];  // copied out: the reply callback may submit, which reuses the slot
            const size_t n = own ? item.len : std::strlen(item.canned);
            std::memcpy(r, own ? item.text : item.canned, n);
            q.head = static_cast<uint8_t>((q.head + 1) % kSlots);
            --q.count;
            sink_.reply(c, r, n);
        }
    }
}

// R15/R16: a queued motion command never reaches the Robin after a STOP. One that expects a reply keeps its slot and
// answers failure in turn; a silent (or Unknown: no guessed reply, as a queue-full refusal) one just goes.
void Arbiter::dropMotion()
{
    for (ClientId c = 0; c < kClients; ++c)
        dropMotionOf(c);
}

void Arbiter::dropMotionOf(ClientId c)
{
    if (c >= kClients)
        return;
    Queue &q     = q_[c];
    uint8_t kept = 0;
    for (uint8_t i = 0; i < q.count; ++i)
    {
        Cmd &cmd = q.items[(q.head + i) % kSlots];
        if (!cmd.canned && isMotion(cmd.text, cmd.len))
        {
            const Shape s = replyShape(cmd.text, cmd.len);
            if (s == Shape::None || s == Shape::Unknown)
                continue;
            cmd.canned = s == Shape::GotoReply ? "1Stopped#" : zero(s);
            if (endsTarget(cmd.text, cmd.len) && held_ && holder_ == c)
                held_ = false;  // its GoTo will not come: free the target for the others now
        }
        q.items[(q.head + kept++) % kSlots] = cmd;  // kept <= i: compacting forward never overwrites an unread slot
    }
    q.count = kept;
}

// The hold cap fired: c's queued target ends answer failure in their own shape instead of going out.
void Arbiter::expireTarget(ClientId c)
{
    Queue &q = q_[c];
    for (uint8_t i = 0; i < q.count; ++i)
    {
        Cmd &cmd = q.items[(q.head + i) % kSlots];
        if (!cmd.canned && endsTarget(cmd.text, cmd.len))
        {
            const Shape s = replyShape(cmd.text, cmd.len);
            cmd.canned    = s == Shape::GotoReply ? "1Target expired#" : zero(s);
        }
    }
}

bool Arbiter::blocked(ClientId c) const
{
    const Queue &q = q_[c];
    const Cmd &cmd = q.items[q.head];
    // Only the head is checked: a client's own commands never overtake each other (LX200 replies carry no ids).
    return held_ && holder_ != c && (isTargetSet(cmd.text, cmd.len) || endsTarget(cmd.text, cmd.len));
}

void Arbiter::send(ClientId c, uint32_t now)
{
    Queue &q       = q_[c];
    const Cmd &cmd = q.items[q.head];
    q.head         = static_cast<uint8_t>((q.head + 1) % kSlots);
    --q.count;

    robin_.write(cmd.text, cmd.len);
    gotoCmd_      = c != 0 && cmd.len == 4 && std::memcmp(cmd.text, ":MS#", 4) == 0;
    const int dir = jogDir(cmd.text, cmd.len);
    if (dir >= 0)
        jog_[dir] = c;
    if (dir >= 0 || endsManualSlew(cmd.text, cmd.len))
        manual_[0] = manual_[1] = armer_ = 0;  // that move ended both slews and the arming: their owners' ends must not stop it
    const int axis = manualAxis(cmd.text, cmd.len);
    if (axis >= 0)
        manual_[axis] = isMotion(cmd.text, cmd.len) ? c : 0;  // a zero speed halts the axis, whoever set it
    else if (cmd.len >= 4 && std::memcmp(cmd.text, ":XSM", 4) == 0)
    {
        if (isMotion(cmd.text, cmd.len))
            armer_ = c;  // :XSM1#
        else
            manual_[0] = manual_[1] = armer_ = 0;  // :XSM with anything but 1 leaves manual mode: both slews end
    }
    // An AZ/ALT hold run (:XCR2+1#) is its starter's once the Drive answers "1#" (finish), until :Q# from anyone or a stop
    // (:XSQ2#) from its owner or the same phone on another slot (Z rule, setIdentity).
    runCmd_ = 0;
    if (cmd.len == 8 && std::memcmp(cmd.text, ":XCR", 4) == 0 && (cmd.text[4] == '2' || cmd.text[4] == '4'))
        runCmd_ = static_cast<uint8_t>(cmd.text[4] == '4' ? 2 : 1);
    else if (cmd.len == 6 && std::memcmp(cmd.text, ":XSQ", 4) == 0 && (cmd.text[4] == '2' || cmd.text[4] == '4'))
        run_[cmd.text[4] == '4'] = 0;
    noteStop(cmd.text, cmd.len);  // :Qa# comes this way
    noteFocus(c, cmd.text, cmd.len);  // no local responder: the Robin runs the focus
    // The bridge's own guide pulses (sub-arcsecond, sent only while the mount tracks) are not motion for moved() and
    // quiet(): main.cpp counts a guiding run itself (its update gates leave the finder's automatic guiding out).
    const bool ownPulse = c == 0 && cmd.len >= 3 && cmd.text[1] == 'M' && (cmd.text[2] == 'g' || cmd.text[2] == 'G');
    if (isMotion(cmd.text, cmd.len) && !ownPulse)
    {
        motionSent_ = true;
        motionMs_   = now;
        if (c != 0 && cmd.text[1] != 'F')  // a focus move (to the Robin's focuser) leaves the mount alone
            ++interventions_;
    }
    if (isTargetSet(cmd.text, cmd.len))
    {
        if (!held_ || holder_ != c)
            holdStartMs_ = now;  // a new hold; the holder re-sending :Sr/:Sd does not restart the cap
        held_   = true;
        holder_ = c;
        holdMs_ = now;
    }
    else if (held_ && holder_ == c && endsTarget(cmd.text, cmd.len))
        held_ = false;

    shape_ = replyShape(cmd.text, cmd.len);
    if (shape_ == Shape::None)
        return;  // silent: done on send
    busy_   = true;
    orphan_ = false;
    drain_  = false;
    owner_  = c;
    sentMs_ = lastMs_ = now;
    got_              = 0;
    hashes_           = 0;
}

// The command in flight is over. R24: the holder's time in flight does not count against its target hold, so a slow
// reply under kReplyCapMs cannot let another client's target in between the holder's :Sr/:Sd and its :MS/:CM.
void Arbiter::finish(uint32_t now)
{
    busy_ = false;
    const bool started = runCmd_ && !orphan_ && !drain_ && got_ == 2 && reply_[0] == '1' && reply_[1] == '#';
    const bool refused = (got_ == 1 && reply_[0] == '#') || (got_ == 2 && reply_[0] == '0' && reply_[1] == '#');
    if (started)
        run_[runCmd_ - 1] = owner_;  // a started run: refused (0#) or a v0.19 Drive (#) leaves the owner as it was
    else if (runCmd_ && (lostQ_ || (!orphan_ && !refused)))
    {
        // The release it held back (the older run goes on otherwise), or no clear answer: it may run with nobody to end
        // it, so it is stopped now and the starter presses again (drop() already stopped an orphan's).
        robin_.write(runCmd_ == 2 ? ":XSQ4#" : ":XSQ2#", 6);
        run_[runCmd_ - 1] = 0;
    }
    runCmd_ = 0;
    if (gotoCmd_ && !drain_ && got_ >= 1 && reply_[0] == '0')
        ++gotos_;  // accepted: the mount slews (its client may have gone meanwhile)
    gotoCmd_ = false;
    lostQ_   = false;
    if (held_ && owner_ == holder_)
        holdMs_ += now - sentMs_;
}

void Arbiter::deliver()
{
    if (!orphan_ && got_ > 0 && got_ <= kReply)
        sink_.reply(owner_, reply_, got_);
}

// A stop went out (from anyone): the runs it ended are nobody's any more. :Q# ends all, :Qa# every jog, :Qx# its one.
void Arbiter::noteStop(const char *cmd, size_t len)
{
    if (len < 3 || cmd[0] != ':' || cmd[1] != 'Q')
        return;
    if (len == 3 && cmd[2] == '#')
    {
        focusRun_ = run_[0] = run_[1] = 0;  // :Q# also stops AZ, ALT and the focus
        lostQ_                        = false;
    }
    const bool all = (len == 3 && cmd[2] == '#') || (len == 4 && cmd[2] == 'a' && cmd[3] == '#');
    const char *d  = len == 4 && cmd[3] == '#' ? std::strchr(kDirs, cmd[2]) : nullptr;
    for (int i = 0; i < 4; ++i)
        if (all || (d && *d && d - kDirs == i))
        {
            jog_[i]        = 0;
            manual_[i / 2] = 0;  // :Qe#/:Qw# stop RA, :Qn#/:Qs# DEC: a manual slew of that axis ends with them
        }
}

void Arbiter::noteFocus(ClientId c, const char *cmd, size_t len)
{
    const int k = focusKind(cmd, len);
    if (k == 1)
        focusRun_ = c;
    else if (k == 2)
        focusRun_ = 0;  // halted, whoever ran it
}

void Arbiter::drain(uint32_t from)
{
    drain_  = true;
    lastMs_ = from;  // the silence window restarts here: a Robin silent so far may still be about to answer
}
}  // namespace bridge
