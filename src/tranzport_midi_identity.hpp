#pragma once

#include <CoreMIDI/CoreMIDI.h>

namespace tranzport {

inline constexpr MIDIUniqueID to_reaper_id = 0x54505A01;
inline constexpr MIDIUniqueID from_reaper_id = 0x54505A02;

inline OSStatus assign_port_id(MIDIEndpointRef endpoint, MIDIUniqueID id)
{
    MIDIObjectRef owner = 0;
    MIDIObjectType type{};
    OSStatus status = MIDIObjectFindByUniqueID(id, &owner, &type);

    if (status == 0 && owner != endpoint)
        return kMIDIIDNotUnique;
    if (status != 0 && status != kMIDIObjectNotFound)
        return status;
    if (status == kMIDIObjectNotFound) {
        status = MIDIObjectSetIntegerProperty(endpoint, kMIDIPropertyUniqueID, id);
        if (status)
            return status;
    }

    SInt32 actual = 0;
    status = MIDIObjectGetIntegerProperty(endpoint, kMIDIPropertyUniqueID, &actual);
    if (status)
        return status;
    return actual == id ? 0 : kMIDIIDNotUnique;
}

} // namespace tranzport
