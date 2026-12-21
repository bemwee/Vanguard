// machineid.h - a stable, anonymous ID for this computer ("VM-3F9A2C71B0D4"). A one-way hash: it is NOT the
// real MAC address or serial number and can't be turned back into them. The owner can revoke one machine with
// it; nothing else leaves the PC.
#pragma once
#include <string>

namespace vg {

/// "VM-" + the first 12 hex digits (upper case) of sha256("vanguard-salt-v11|" + raw)
std::string machineIdFrom(const std::string& raw);
/// the identifiers of this computer joined with "|" (Windows: MachineGuid, C: serial, computer name;
/// elsewhere: machine-id, host name)
std::string rawMachineInfo();
std::string machineId();
// "VM-" + 12 hex digits
bool validMachineId(const std::string& id);

// namespace vg
}  // namespace vg
