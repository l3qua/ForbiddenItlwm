// SPDX-License-Identifier: GPL-2.0-or-later
#pragma once

namespace ItlIwmAWDL {

enum class Profile { Unsupported, MQ9000, Legacy8000 };

constexpr Profile profile(unsigned vendor, unsigned device, unsigned subvendor, unsigned subsystem)
{
    if (vendor != 0x8086 || subvendor != 0x8086)
        return Profile::Unsupported;
    if (device == 0x9df0 && subsystem == 0x0264)
        return Profile::MQ9000;
    if (device == 0x24f3 && subsystem == 0x0050)
        return Profile::Legacy8000;
    return Profile::Unsupported;
}

// Pair the image with its RX descriptor path. Other API 36 devices are untested.
inline bool firmwareMatches(Profile p, const char *image, const char *release)
{
    if (!image || !release)
        return false;
    if (p == Profile::Legacy8000)
        return !__builtin_strcmp(image, "iwm-8000C-36") && !__builtin_strcmp(release, "36.ca7b901d.0");
    return p == Profile::MQ9000 && !__builtin_strcmp(image, "iwm-9000-46") &&
        !__builtin_strcmp(release, "46.4e1ceb39.0");
}

constexpr bool capabilitiesMatch(Profile p, bool family8000, bool mq, bool dqa)
{
    return dqa && ((p == Profile::MQ9000 && mq) ||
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
