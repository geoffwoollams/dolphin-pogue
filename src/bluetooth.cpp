// What the core asks of BlueZ for real Wii Remotes. The library is opened only when they are wanted, so that the program also
// starts where it isn't installed, and leaves the computer's Bluetooth alone otherwise.
#include "common.h"
#include "settings.h"

#include <bluetooth/bluetooth.h>
#include <bluetooth/hci.h>
#include <bluetooth/hci_lib.h>

#include <cerrno>
#include <dlfcn.h>

namespace {

template <typename Function>
Function Find(const char* name, Function)
{
  static void* const library = [] {
    void* const opened = dlopen("libbluetooth.so.3", RTLD_NOW);
    if (!opened) pogue::Log("error Bluetooth can't be used: %s", dlerror());
    return opened;
  }();
  return library ? reinterpret_cast<Function>(dlsym(library, name)) : nullptr;
}

int Missing()
{
  errno = EOPNOTSUPP;
  return -1;
}

} // namespace

extern "C" int hci_get_route(bdaddr_t* address)
{
  if (!pogue::On("wii_remotes")) return Missing();
  static const auto call = Find("hci_get_route", &hci_get_route);
  return call ? call(address) : Missing();
}

extern "C" int hci_open_dev(int device)
{
  static const auto call = Find("hci_open_dev", &hci_open_dev);
  return call ? call(device) : Missing();
}

extern "C" int hci_read_remote_name_with_clock_offset(int device, const bdaddr_t* address, uint8_t mode, uint16_t offset, int length, char* name, int wait)
{
  static const auto call = Find("hci_read_remote_name_with_clock_offset", &hci_read_remote_name_with_clock_offset);
  return call ? call(device, address, mode, offset, length, name, wait) : Missing();
}
