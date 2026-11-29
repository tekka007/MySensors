# Code review: modernization, optimization and size reduction

This document collects suggestions from a repository review that focused on overflow errors,
security, risks and dead code. The fixes for the bugs found are in the commits on this branch.
The items below were not implemented; they are proposals for future work.

## Shrink

1. **Merge the two signing backends.**
   `core/MySigningAtsha204.cpp` and `core/MySigningAtsha204Soft.cpp` (about 750 lines together)
   duplicate the nonce handling, signature layout and verification logic; only the HMAC
   calculation differs. A shared implementation with a small backend hook would remove about
   300 lines and prevent a fix landing in one backend but not the other (the signature length
   bypass fixed on this branch existed in both).
2. **Retire legacy drivers.**
   - The old RFM69 driver (about 2,000 lines) is still the default unless `MY_RFM69_NEW_DRIVER`
     is set.
   - PJON is 1.3 MB of vendored code, and some radios are unmaintained.
   - There are 48 "deprecated / remove for 3.0" shims.

   These could move to optional add-ons.
3. **Deduplicate the Ethernet gateway.**
   `core/MyGatewayTransportEthernet.cpp` has two copies of `_readFromClient` and three
   client-handling variants (ESP, Linux, ATmega1284P). One client-slot abstraction would cover
   them all.
4. **Trim flash usage.**
   - The core has about 180 debug format strings; compact numeric log codes would save flash on
     AVR even with debug enabled.
   - The 3,000-line `MyConfig.h` could be split per transport or generated.

## Optimize

5. **Remove blocking delays.**
   `delay(hwMillis() & 0x3ff)` in the find-parent and discovery replies, and `delay(5)` /
   `delay(50)` before ACKs, block the main loop for up to a second. A scheduled, non-blocking
   send would keep processing incoming messages.
6. **Drop floating point on AVR.**
   `dtostrf` and `float` in `MyMessage` pull in the float library. Fixed-point formatting would
   save several KB of flash.
7. **Avoid redundant copies.**
   Whole `MyMessage` objects (33 bytes) are copied at several points in the gateway path;
   passing references avoids this.
8. **Replace `String` in `MyDiagnostics.cpp`** with a fixed buffer to avoid heap fragmentation.

## Modernize

9. **Use a real build structure.**
   `MySensors.h` `#include`s about 80 `.cpp` files. Proper headers plus a library build (or
   consistent `inline`/`LOCAL` linkage) would allow dead-code elimination and faster
   incremental builds.
10. **Adopt modern C++ for safety.**
    - `constexpr` instead of macros, `enum class` for commands and types.
    - `static_assert` checks on buffer sizes, for example `MAX_MESSAGE_SIZE <= 32` when
      encryption is enabled.
    - `std::array` or span-style helpers instead of raw pointer plus length.

    Several of the overflows fixed on this branch would have become compile-time or type
    errors.
11. **Add tests and tooling.**
    - Host-side unit and fuzz tests for the parsers of untrusted input:
      `protocolSerial2MyMessage`, `protocolMQTT2MyMessage` and `MyMultiMessage::getNext`.
    - An AddressSanitizer build of the Linux gateway in CI (this found the use-after-free in
      `EthernetServer::begin()` and the stack overflow in the stream parser).
    - A pinned astyle version: current astyle releases want to reformat files on the base
      branch.
12. **Plan protocol v3 changes.**
    Signatures are very short (a 23-byte payload carries only 1 byte of real HMAC), and
    encryption uses AES-CBC with a zero IV. Both need a protocol version bump to fix properly.

## Residual risks of the fixes on this branch

- The radio transport, signing, encryption and OTA fixes were compiled and reviewed but not
  run on hardware, and no Arduino/AVR build was done. Test them on real nodes before merging.
- Not reviewed in depth: the vendored PJON and BCM drivers, most radio drivers apart from their
  receive paths, and the per-architecture hardware code.
- Behaviour changes:
  - Multi-messages are only unpacked for `C_SET` messages.
  - OTA images larger than the erased flash area (or 64K) are rejected.
  - The Linux client binds to an ephemeral source port.
  - Files created in daemon mode get permissions 0640 instead of world-writable.
