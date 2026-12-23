//
//  AutoUnlockRanging.hpp
//  Opt-in experimental Auto Unlock ranging with AWDL RSSI proximity gate (issue #85).
//
//  Enabled explicitly by the -itlawdlfakeranging boot argument on verified
//  builds. Gates synthetic measurement delivery on recent AWDL Wi-Fi RSSI for
//  the ranging peer (default threshold -68 dBm, configurable via
//  itlrange_min_rssi=<dBm>; set itlrange_min_rssi=-120 to bypass the gate).
//

#ifndef AutoUnlockRanging_hpp
#define AutoUnlockRanging_hpp

#include <IOKit/IOService.h>
#include <stdint.h>

namespace AutoUnlockRanging {

constexpr unsigned kCapsMask = 132;

void init(IOService *owner);
void stop(IOService *owner);
void cleanup(IOService *owner);
bool enabled();
void notePeerRssi(const uint8_t *mac, int32_t rssi, uint32_t channel);

IOReturn handleEnable(IOService *controller, const void *data);
IOReturn handleStart(IOService *controller, const void *data);
IOReturn handleAuthenticate(IOService *controller, const void *data);

} // namespace AutoUnlockRanging

#endif /* AutoUnlockRanging_hpp */
