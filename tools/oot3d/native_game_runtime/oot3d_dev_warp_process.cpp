#include "oot3d_dev_warp.h"

#include "oot3d_native_a32_process.h"

#include <array>

namespace Oot3dNativeGame {

namespace {

class DevWarpProcessGuest final : public DevWarpGuest {
 public:
  DevWarpProcessGuest(NativeA32Process &process, const DevWarpGuestCode &code) : mProcess(process), mCode(code) {}

  bool Read(uint32_t address, std::span<uint8_t> bytes) override {
    return mProcess.Memory().ReadBytes(address, bytes);
  }

  bool Write(uint32_t address, std::span<const uint8_t> bytes) override {
    return mProcess.Memory().WriteBytes(address, bytes);
  }

  bool RequestTransition(uint32_t playState, uint16_t entrance, bool *accepted, std::string *error) override {
    constexpr uint32_t kDirectCallReturn = 0x60000000U;
    constexpr uint32_t kTransitionTriggerStart = 20U;
    const std::array<uint32_t, 3> arguments{playState, entrance, kTransitionTriggerStart};
    uint32_t result = 0U;
    if (!mProcess.InvokeFunctionWithResult(mCode.RequestTransition, arguments, kDirectCallReturn, &result, error))
      return false;
    *accepted = result != 0U;
    if (!*accepted) return true;
    const std::array<uint32_t, 1> prepare{playState};
    return mProcess.InvokeFunction(mCode.PrepareTransitionEffect, prepare, kDirectCallReturn, error);
  }

 private:
  NativeA32Process &mProcess;
  DevWarpGuestCode mCode;
};

} // namespace

std::unique_ptr<DevWarpGuest> MakeDevWarpProcessGuest(NativeA32Process &process, const DevWarpGuestCode &code) {
  return std::make_unique<DevWarpProcessGuest>(process, code);
}

} // namespace Oot3dNativeGame
