/**
 * @file MeadeParserExtra.cpp
 * @brief Extra-family (`:X...`) dispatcher for the Meade LX200 parser.
 *
 * Two-level dispatch: :X<family><leaf-payload> where family is one of
 * FR (factory reset), D (drift alignment), G (Get-leaves), S (Set-leaves),
 * L (Level-leaves), N (network leaves, MeadeParserNetwork.cpp), P (the pointing model, OAC m25)
 * or K (the load check, OAC m20).
 */

#include "MeadeParser.hpp"
#include "MeadeParserHelpers.hpp"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

namespace oat
{
namespace core
{
namespace meade
{

namespace
{

void handleExtraGetLeaf(MeadeResponse &r, const char *leafInput, IMeadeExtraHandlers &h)
{
    if (leafInput == nullptr || leafInput[0] == '\0')
    {
        return;
    }

    if (isExact(leafInput, "R"))
    {
        fillNumericFloatResponse(r, h.onGetRaStepsPerDegree(), 1);
        return;
    }
    if (isExact(leafInput, "D"))
    {
        fillNumericFloatResponse(r, h.onGetDecStepsPerDegree(), 1);
        return;
    }
    if (isExact(leafInput, "DL"))
    {
        ExtraDecLimits lim = h.onGetDecLimits();
        fillDecLimitsPairResponse(r, lim.lo, lim.hi);
        return;
    }
    if (isExact(leafInput, "DLL"))
    {
        fillNumericFloatResponse(r, h.onGetDecLimits().lo, 1);
        return;
    }
    if (isExact(leafInput, "DLU"))
    {
        fillNumericFloatResponse(r, h.onGetDecLimits().hi, 1);
        return;
    }
    if (startsWith(leafInput, "DL"))
    {
        fillBooleanResponse(r, false);
        return;
    }
    if (isExact(leafInput, "DP"))
    {
        fillBooleanResponse(r, false);
        return;
    }
    if (isExact(leafInput, "S"))
    {
        fillNumericFloatResponse(r, h.onGetTrackingSpeedCalibration(), 5);
        return;
    }
    if (isExact(leafInput, "ST"))
    {
        fillNumericFloatResponse(r, h.onGetRemainingSafeTime(), 7);
        return;
    }
    if (isExact(leafInput, "T"))
    {
        fillNumericFloatResponse(r, h.onGetTrackingSpeed(), 7);
        return;
    }
    if (isExact(leafInput, "B"))
    {
        fillIntResponse(r, h.onGetBacklashSteps());
        return;
    }
    if (isExact(leafInput, "A"))
    {
        fillNumericFloatResponse(r, h.onGetAltStepsPerDegree(), 1);
        return;
    }
    if (isExact(leafInput, "AH"))
    {
        fillFramedTextResponse(r, h.onGetAutoHomingStates());
        return;
    }
    if (isExact(leafInput, "AA"))
    {
        ExtraAzAltPositions p = h.onGetAzAltPositions();
        fillLongPairPipeResponse(r, p.az, p.alt);
        return;
    }
    if (isExact(leafInput, "Z"))
    {
        fillNumericFloatResponse(r, h.onGetAzStepsPerDegree(), 1);
        return;
    }
    if (startsWith(leafInput, "C"))
    {
        // Payload format: "<ra>*<dec>" — float pair separated by '*'.
        const char *payload = leafInput + 1;
        const char *star    = strchr(payload, '*');
        if (star == nullptr || star == payload)
        {
            return;
        }
        const float raCoord    = parseDecimal(payload);
        const float decCoord   = parseDecimal(star + 1);
        ExtraStepperCoords pos = h.onGetTargetCoordinatePositions(raCoord, decCoord);
        fillLongPairPipeResponse(r, pos.raPos, pos.decPos);
        return;
    }
    if (isExact(leafInput, "MS"))
    {
        fillFramedTextResponse(r, h.onGetStepperInfo());
        return;
    }
    if (startsWith(leafInput, "M"))
    {
        fillFramedTextResponse(r, h.onGetMountHardwareInfo());
        return;
    }
    if (isExact(leafInput, "O"))
    {
        fillLiteralResponse(r, h.onGetLogBuffer());
        return;
    }
    // H-family keys: order matters — exact matches ("HR", "HD", "HS", "H")
    // must precede startsWith("H") which acts as catch-all for unknown H- keys.
    if (isExact(leafInput, "HR"))
    {
        fillLongResponse(r, h.onGetRaHomingOffset());
        return;
    }
    if (isExact(leafInput, "HD"))
    {
        fillLongResponse(r, h.onGetDecHomingOffset());
        return;
    }
    if (isExact(leafInput, "HS"))
    {
        fillHemisphereResponse(r, h.onGetHemisphere());
        return;
    }
    if (isExact(leafInput, "H"))
    {
        ExtraHms t = h.onGetHourAngle();
        fillCompactHmsResponse(r, t.hours, t.minutes, t.seconds);
        return;
    }
    if (startsWith(leafInput, "H"))
    {
        fillBooleanResponse(r, false);
        return;
    }
    if (isExact(leafInput, "L"))
    {
        ExtraHms t = h.onGetLocalSiderealTime();
        fillCompactHmsResponse(r, t.hours, t.minutes, t.seconds);
        return;
    }
    if (isExact(leafInput, "N"))
    {
        fillFramedTextResponse(r, h.onGetNetworkStatus());
        return;
    }
    return;
}

void handleExtraSetLeaf(MeadeResponse &r, const char *leafInput, IMeadeExtraHandlers &h)
{
    (void) r;  // Set-leaves produce no response body
    if (leafInput == nullptr || leafInput[0] == '\0')
    {
        return;
    }

    if (isExact(leafInput, "DLl"))
    {
        h.onClearDecLimitLower();
        return;
    }
    if (isExact(leafInput, "DLu"))
    {
        h.onClearDecLimitUpper();
        return;
    }
    if (startsWith(leafInput, "DLL"))
    {
        const char *payload    = leafInput + 3;
        const bool havePayload = payload[0] != '\0';
        const float value      = havePayload ? parseDecimal(payload) : 0.0f;
        h.onSetDecLimitLower(havePayload, value);
        return;
    }
    if (startsWith(leafInput, "DLU"))
    {
        const char *payload    = leafInput + 3;
        const bool havePayload = payload[0] != '\0';
        const float value      = havePayload ? parseDecimal(payload) : 0.0f;
        h.onSetDecLimitUpper(havePayload, value);
        return;
    }
    if (startsWith(leafInput, "DP"))
    {
        return;
    }
    if (startsWith(leafInput, "HR"))
    {
        h.onSetRaHomingOffset(strtol(leafInput + 2, nullptr, 10));
        return;
    }
    if (startsWith(leafInput, "HD"))
    {
        h.onSetDecHomingOffset(strtol(leafInput + 2, nullptr, 10));
        return;
    }
    if (startsWith(leafInput, "D") && leafInput[1] != '\0')
    {
        const float v = parseDecimal(leafInput + 1);
        if (v > 0.0f)
        {
            h.onSetDecStepsPerDegree(v);
        }
        return;
    }
    if (startsWith(leafInput, "R"))
    {
        h.onSetRaStepsPerDegree(parseDecimal(leafInput + 1));
        return;
    }
    if (startsWith(leafInput, "A"))
    {
        h.onSetAzStepsPerDegree(parseDecimal(leafInput + 1));
        return;
    }
    if (startsWith(leafInput, "L"))
    {
        h.onSetAltStepsPerDegree(parseDecimal(leafInput + 1));
        return;
    }
    if (startsWith(leafInput, "S"))
    {
        h.onSetTrackingSpeedCalibration(parseDecimal(leafInput + 1));
        return;
    }
    if (startsWith(leafInput, "T"))
    {
        h.onSetTrackingStepperPosition(strtol(leafInput + 1, nullptr, 10));
        return;
    }
    if (startsWith(leafInput, "M"))
    {
        h.onSetManualSlewMode(leafInput[1] == '1');
        return;
    }
    if (startsWith(leafInput, "X"))
    {
        h.onSetRaManualSpeed(parseDecimal(leafInput + 1));
        return;
    }
    if (startsWith(leafInput, "Y"))
    {
        h.onSetDecManualSpeed(parseDecimal(leafInput + 1));
        return;
    }
    if (startsWith(leafInput, "Q"))  // OAC v0.20: stop the AZ/ALT hold run of axis id 0..4, silent
    {
        if (leafInput[1] >= '0' && leafInput[1] <= '4' && leafInput[2] == '\0')
        {
            h.onHoldStop(static_cast<uint8_t>(leafInput[1] - '0'));
        }
        return;
    }
    if (startsWith(leafInput, "B"))
    {
        h.onSetBacklashCorrection(static_cast<int>(strtol(leafInput + 1, nullptr, 10)));
        return;
    }
}

void handleExtraLevelLeaf(MeadeResponse &r, const char *leafInput, IMeadeExtraHandlers &h)
{
    if (!h.onLevelIsAvailable())
    {
        fillBooleanResponse(r, false);
        return;
    }

    if (leafInput == nullptr || leafInput[0] == '\0')
    {
        return;
    }

    if (startsWith(leafInput, "GR"))
    {
        ExtraPitchRoll pr = h.onLevelGetReferenceAngles();
        fillAnglePair4Response(r, pr.pitch, pr.roll);
        return;
    }
    if (startsWith(leafInput, "GC"))
    {
        ExtraPitchRoll pr = h.onLevelGetCurrentAngles();
        fillAnglePair4Response(r, pr.pitch, pr.roll);
        return;
    }
    if (startsWith(leafInput, "GT"))
    {
        fillNumericFloatResponse(r, h.onLevelGetTemperature(), 1);
        return;
    }
    if (startsWith(leafInput, "G"))
    {
        return;
    }
    if (startsWith(leafInput, "SP"))
    {
        h.onLevelSetReferencePitch(parseDecimal(leafInput + 2));
        fillBooleanResponse(r, true);
        return;
    }
    if (startsWith(leafInput, "SR"))
    {
        h.onLevelSetReferenceRoll(parseDecimal(leafInput + 2));
        fillBooleanResponse(r, true);
        return;
    }
    if (startsWith(leafInput, "S"))
    {
        return;
    }
    if (startsWith(leafInput, "1"))
    {
        h.onLevelStartup();
        fillBooleanResponse(r, true);
        return;
    }
    if (startsWith(leafInput, "0"))
    {
        h.onLevelShutdown();
        fillBooleanResponse(r, true);
        return;
    }

    // Echo "L" + the original leaf input, matching legacy behavior.
    char echoed[MeadeResponse::Capacity];
    echoed[0] = 'L';
    size_t i  = 0;
    for (; leafInput[i] != '\0' && (i + 2) < sizeof(echoed); ++i)
    {
        echoed[i + 1] = leafInput[i];
    }
    echoed[i + 1] = '\0';
    fillLevelUnknownResponse(r, echoed);
}

// :XP (OAC m25, docs/lx200-extensions.md): the pointing model. Any client may send it: every value is checked strictly
// (digits, ranges, separators, nothing after the last field); anything malformed or refused replies "0#" and changes
// nothing.
void handleExtraPointingLeaf(MeadeResponse &r, const char *leaf, IMeadeExtraHandlers &h)
{
    const char *p = leaf + 1;
    bool ok       = false;
    char out[64];
    switch (leaf[0])
    {
        case 'R':  // the raw position: <raArcsec>,<decArcSec>,<side 0|1>,<epoch>,<lstSec>
            {
                ExtraPointingRaw raw;
                if (*p == '\0' && h.onPointingRaw(raw))
                {
                    snprintf(out, sizeof out, "%ld,%ld,%d,%u,%ld", raw.raArcsec, raw.decArcsec, raw.flipped ? 1 : 0, raw.epoch, raw.lstSec);
                    fillFramedTextResponse(r, out);
                    return;
                }
                break;
            }
        case 'T':  // <k 0..5>,<arcsec -7200..7200>
            {
                unsigned k = 0, v = 0;
                ok                  = readUnsigned(p, 1, 5, k) && expect(p, ',');
                const bool negative = ok && expect(p, '-');
                ok                  = ok && readUnsigned(p, 4, 7200, v) && *p == '\0'
                     && h.onPointingStage(static_cast<uint8_t>(k), negative ? -static_cast<long>(v) : static_cast<long>(v));
                break;
            }
        case 'A':  // <epoch 0..65535>,<sides 1..3>
            {
                unsigned epoch = 0, sides = 0;
                ok = readUnsigned(p, 5, 65535, epoch) && expect(p, ',') && readUnsigned(p, 1, 3, sides) && sides > 0 && *p == '\0'
                     && h.onPointingActivate(epoch, static_cast<uint8_t>(sides));
                break;
            }
        case 'C':
            ok = *p == '\0' && h.onPointingClear();
            break;
        case 'G':  // <on>,<epoch>,<ih>,<id>,<ch>,<np>,<ma>,<me>,<sides>
            {
                ExtraPointingState st;
                if (*p == '\0' && h.onPointingState(st))
                {
                    snprintf(out,
                             sizeof out,
                             "%d,%u,%ld,%ld,%ld,%ld,%ld,%ld,%u",
                             st.on ? 1 : 0,
                             st.epoch,
                             st.terms[0],
                             st.terms[1],
                             st.terms[2],
                             st.terms[3],
                             st.terms[4],
                             st.terms[5],
                             st.sides);
                    fillFramedTextResponse(r, out);
                    return;
                }
                break;
            }
        default:
            break;
    }
    fillIntResponse(r, ok ? 1 : 0);
}

// :XK (OAC m20, docs/lx200-extensions.md): the load check. Every reply ends with '#'.
void handleExtraLoadLeaf(MeadeResponse &r, const char *leaf, IMeadeExtraHandlers &h)
{
    if (isExact(leaf, "R"))
    {
        fillFramedTextResponse(r, h.onLoadResult());
        return;
    }
    if (startsWith(leaf, "P"))
    {
        const bool ok = (leaf[1] == 'R' || leaf[1] == 'D') && (leaf[2] == '+' || leaf[2] == '-') && leaf[3] == '\0';
        fillFramedTextResponse(r, ok ? h.onLoadProfile(static_cast<uint8_t>((leaf[1] == 'D' ? 2 : 0) + (leaf[2] == '-' ? 1 : 0))) : "");
        return;
    }
    const bool start = leaf[0] == 'S' && leaf[1] >= '1' && leaf[1] <= '3' && leaf[2] == '\0';
    fillIntResponse(r, (start && h.onLoadStart(static_cast<uint8_t>(leaf[1] - '0'))) || (isExact(leaf, "B") && h.onLoadSave()) ? 1 : 0);
}

}  // namespace

void handleMeadeExtra(MeadeResponse &r, const char *suffix, IMeadeExtraHandlers &h)
{
    if (suffix == nullptr || suffix[0] == '\0')
    {
        return;
    }

    if (startsWith(suffix, "FR"))
    {
        h.onFactoryReset();
        fillBooleanResponse(r, true);
        return;
    }

    if (startsWith(suffix, "D"))
    {
        const int duration = static_cast<int>(strtol(suffix + 1, nullptr, 10)) - 3;
        h.onDriftAlignment(duration);
        return;
    }

    if (startsWith(suffix, "G"))
    {
        handleExtraGetLeaf(r, suffix + 1, h);
        return;
    }

    if (startsWith(suffix, "S"))
    {
        handleExtraSetLeaf(r, suffix + 1, h);
        return;
    }

    if (startsWith(suffix, "L"))
    {
        handleExtraLevelLeaf(r, suffix + 1, h);
        return;
    }

    if (startsWith(suffix, "N"))
    {
        handleMeadeExtraNet(r, suffix + 1, h);
        return;
    }

    if (startsWith(suffix, "P"))
    {
        handleExtraPointingLeaf(r, suffix + 1, h);
        return;
    }

    if (startsWith(suffix, "K"))
    {
        handleExtraLoadLeaf(r, suffix + 1, h);
        return;
    }
}

}  // namespace meade
}  // namespace core
}  // namespace oat
