// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace ItlIwmAWDL {

enum class Profile { Unsupported, MQ9000, Legacy8000 };

// Use the hardware family already identified by iwm_attach().
constexpr Profile profile(bool family8000, bool family9000)
{
    if (family8000 == family9000)
        return Profile::Unsupported;
    return family8000 ? Profile::Legacy8000 : Profile::MQ9000;
}

// Pair known firmware images and releases with their RX descriptor path.
// 8265 and 9260 eligibility is experimental, pending hardware validation.
inline bool firmwareMatches(Profile p, const char *image, const char *release)
{
    if (!image || !release)
        return false;
    if (p == Profile::Legacy8000)
        return (!__builtin_strcmp(image, "iwm-8000C-36") ||
                !__builtin_strcmp(image, "iwm-8265-36")) && !__builtin_strcmp(release, "36.ca7b901d.0");
    return p == Profile::MQ9000 && (!__builtin_strcmp(image, "iwm-9000-46") ||
        !__builtin_strcmp(image, "iwm-9260-46")) &&
        !__builtin_strcmp(release, "46.4e1ceb39.0");
}

constexpr bool capabilitiesMatch(Profile p, bool family8000, bool mq, bool dqa)
{
    return dqa && ((p == Profile::MQ9000 && !family8000 && mq) ||
                   (p == Profile::Legacy8000 && family8000 && !mq));
}

constexpr bool channelPermitted(unsigned channel, unsigned associated, bool valid, bool activeScan,
                                bool radar, bool hostActive, bool passive, bool noAdhoc)
{
    // ACTIVE controls initiating scans. A currently associated infrastructure
    // link is sufficient for same-channel AWDL, but never overrides SKU/geo
    // validity, radar restrictions, or an explicit no-adhoc host restriction.
    const bool onAssociatedChannel = channel != 0 && channel == associated;
    return channel != 0 && valid && !radar && hostActive && !noAdhoc &&
        (onAssociatedChannel || (activeScan && !passive));
}

constexpr bool sharedChannel(unsigned station, unsigned phy, bool permitted)
{
    return station != 0 && station == phy && permitted;
}

constexpr bool promiscuousDataRx(bool awdlEnabled, bool explicitRxArgument)
{
    return awdlEnabled && explicitRxArgument;
}

constexpr unsigned long long settleUS = 5000000;

}
