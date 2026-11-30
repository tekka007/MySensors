# Code review: structure, refactoring, cleanup and modernization

This document collects proposals from a full review of the repository (core, hardware
abstraction layers, transports, crypto, vendored drivers, Linux port, examples, tests and
build tooling). The security and overflow fixes found during the review are in
[tekka007/MySensors#2](https://github.com/tekka007/MySensors/pull/2); everything below is a
proposal for future work, ordered roughly by benefit.

Numbers are line counts of `.c/.cpp/.h/.ino/.S` files at the time of the review.

| Area | Files | Lines |
|---|---:|---:|
| `core/` | 38 | 11,100 |
| `hal/architecture/` (9 platforms, Linux 11,000 of it) | 96 | 18,400 |
| `hal/transport/` (8 transports, PJON 13,300 of it) | 89 | 26,100 |
| `hal/crypto/` | 20 | 3,700 |
| `drivers/` (vendored libraries) | 37 | 11,500 |
| `examples/` | 52 | 10,600 |
| `tests/` (compile-only sketches) | 18 | 600 |
| `MyConfig.h` | 1 | 3,000 |

## 1. Structure and build

1. **Stop including `.cpp` files from `MySensors.h`.**
   `MySensors.h` selects about 80 `.cpp` files with `#if` chains and includes them into the
   sketch, so the whole library is one translation unit configured by the sketch's `#define`s.
   This makes incremental builds impossible, hides missing declarations (functions are used
   before they are declared), and lets every file see every other file's globals and macros.
   A staged path that keeps the "define in sketch" user experience:
   - Give each module a real header with declarations only, and make module-private state
     `static` (or in an anonymous namespace).
   - Move the platform, transport and gateway selection into three small "selection" headers
     (`hal/architecture/MyHwSelect.h`, `hal/transport/MyTransportSelect.h`,
     `core/MyGatewaySelect.h`) instead of one 500-line `MySensors.h`.
   - Longer term, consider a configuration header (`MySensorsConfig.h` found via
     `__has_include`) so the library can be compiled separately (PlatformIO, CMake, Linux).
2. **Split `MyConfig.h` (3,000 lines, 298 `#define`s, 20 groups).**
   One file per group (`config/MyConfigRF24.h`, `config/MyConfigGateway.h`, ...) included by a
   short `MyConfig.h`. Validation of incompatible options (`#error` checks that are currently
   spread between `MyConfig.h`, `MySensors.h` and individual `.cpp` files) belongs in one
   `MyConfigCheck.h`.
3. **Make the transport count check generic.**
   `MySensors.h` defines one `__XXXCNT` macro per transport (eight `#if/#else` blocks) to detect
   more than one enabled transport, and the list of transport macros is repeated three times.
   One `MY_TRANSPORT_COUNT` expression, or a single selection header that `#error`s on a second
   selection, removes the repetition and the risk of forgetting a new transport in one list.
4. **Replace per-architecture `main()` copies.**
   Nine `MyMain*.cpp` files (811 lines) contain the same `_begin(); for(;;) { _process();
   loop(); }` loop with small differences (USB attach, `serialEventRun`, watchdog). Provide one
   `mysensorsRun()` loop body in core and keep only the platform hooks per architecture.
   ESP8266 replaces the core's `setup`/`loop` by `#define` and `#include <core_esp8266_main.cpp>`;
   this breaks whenever the ESP8266 core changes and should use the standard `setup()/loop()`
   entry points instead.
5. **Use type aliases instead of preprocessor renaming.**
   `#define EthernetClient WiFiClient` / `#define EthernetServer WiFiServer` in the gateway
   transports rename types for everything included afterwards. `using GatewayClient =
   WiFiClient;` scoped to the file has the same effect without leaking.
6. **Unify `LOCAL`.** `#define LOCAL static` is defined separately in the RF24, RFM95 and RFM69
   driver headers; define it once (or use `static` directly).

## 2. Refactoring: remove duplication

1. **Shared packet-radio link layer for RFM69, RFM95, SX126x and CC1101.**
   The four drivers (about 9,800 lines together, including the old RFM69 driver) each
   implement the same link layer:
   - Packet header with sender, recipient, sequence number and control flags.
   - ACK packets that carry the received RSSI (and SNR/LQI).
   - `sendWithRetry()` with the same retry/ACK/ATC loop, and the same random CSMA back-off.
   - Automatic transmit power control (ATC), RSSI conversions and the power-percent API.

   A common `MyRadioLink` module, parameterised by a small driver interface (send raw frame,
   receive raw frame, set mode, read RSSI, set power), would remove roughly a third of each
   driver and make behaviour consistent. The duplicates have already drifted: SX126x and
   CC1101 used a wrap-around-unsafe timeout (`hwMillis() < start + timeout`, fixed in #2)
   while RFM69/RFM95 used the correct form. Header layouts and sequence number widths also
   differ (`uint16_t` "will change to `uint8_t` in 3.0" in RFM95 and SX126x).
2. **Merge the two signing backends.**
   `core/MySigningAtsha204.cpp` and `core/MySigningAtsha204Soft.cpp` (750 lines) duplicate nonce
   handling, signature layout, whitelisting and verification; only the HMAC primitive differs.
   One implementation with a backend function table removes about 300 lines. The signature
   length bypass fixed in #2 existed in both copies.
3. **One crypto implementation per primitive.**
   `hal/crypto/AVR` and `hal/crypto/generic` (3,500 lines) contain two AES implementations, two
   SHA-256 implementations (C and AVR assembler) and two different HMAC-SHA256 APIs. Keep one
   portable C implementation of each, with the AVR assembler SHA-256 as an optional fast path
   behind the same API.
4. **Ethernet gateway client handling.**
   `core/MyGatewayTransportEthernet.cpp` has three client-management variants (ESP/Linux with
   `hasClient()`, ATmega1284P with a client array, single-client W5100/ENC28J60), two copies of
   `_readFromClient`, and `gatewayTransportAvailable()` is 154 lines of nested `#if`s. A small
   client-slot abstraction (accept, read line, broadcast, drop) per network stack would reduce
   this to one code path.
5. **Line reader shared by serial and Ethernet gateways.**
   The "append char until newline, reject when too long" logic exists in the serial gateway and
   twice in the Ethernet gateway. A shared `LineBuffer` helper removes the copies and the risk
   of one of them getting the bounds wrong.
6. **Hardware HAL defaults.**
   Every architecture re-implements the same stubs (`hwSleep` variants returning
   `MY_SLEEP_NOT_POSSIBLE`, `hwCPUVoltage`/`hwCPUFrequency`/`hwFreeMem` returning
   `FUNCTION_NOT_SUPPORTED`, `hwCPUTemperature` returning -127) and the same macros
   (`hwDigitalWrite`, `hwMillis`, ...). Provide weak default implementations in
   `MyHwHAL.cpp` and let architectures override only what they support.
7. **Hex helpers.** Hex encoding/decoding exists in `MyHelperFunctions`, `MyProtocol`,
   `MyMessage::getCustomString()`, `hwDebugBuf2Str()`, the diagnostics (`PrintHex8`) and the
   Linux key parser. One pair of
   bounded `hexEncode()`/`hexDecode()` functions is enough.

## 3. Refactoring: break up large functions and shared state

1. **`transportProcessMessage()` (297 lines)** handles length/signature checks, routing table
   updates, echo replies, all internal message types, OTA, multi-messages and relaying in one
   function. Split it into a validation step and handlers (`handleInternal()`,
   `handleBroadcast()`, `handleRelay()`, ...) dispatched by command/type.
2. **Other functions over 100 lines:** `gatewayTransportAvailable()` (Ethernet, 154),
   `_begin()` (110), `sleepHandler()` (110), `signerInternalProcessPresentation()` (110),
   `firmwareOTAUpdateProcess()` (104), `_processInternalCoreMessage()` (103). Most of their
   length is `#if` nesting: `MySensorsCore.cpp` has 66 `#if` blocks in 856 lines,
   `MyTransport.cpp` 49 and the gateway transports 40 each. Compile-time feature flags can be
   moved into small `static inline` hooks that are empty when the feature is off, so the main
   flow reads linearly.
3. **Global message buffers.** `_msg` and `_msgTmp` are globals shared through `extern` by
   seven files; `_msgTmp` is used in 70 places. Any nested call (signing waits and processes
   incoming messages, echo replies, OTA requests, presentation inside a callback) can
   overwrite a message that is still being built. Prefer local `MyMessage` objects for
   outgoing messages and pass the received message by reference to handlers.
4. **Signing backend selection by macro renaming** (`#define signerBackendInit
   signerAtsha204SoftInit`, twelve `extern` declarations) becomes a `const` struct of function
   pointers or a template parameter once the backends are merged (2.2).

## 4. Cleanup: dead, unused and vendored code

1. **PJON: about 1 MB of unused vendored code.** Only `PJON.h` and the `SoftwareBitBang`
   strategy are used, but the whole PJON tree (104 files, 1.3 MB) is vendored, including
   eleven other strategies, routers, images and specification documents. Keep only the files
   that are compiled, or fetch PJON as a dependency.
2. **Legacy RFM69 driver.** `hal/transport/RFM69/driver/old` (about 2,000 lines) is still the
   default unless `MY_RFM69_NEW_DRIVER` is defined. Make the new driver the default and remove
   the old one in the next major release.
3. **Duplicated ATSHA204 driver in an example.** `examples/SecurityPersonalizer` ships its own
   `sha204_library` (1,330 lines) although `drivers/ATSHA204` provides the same functionality;
   the example could use the library driver.
4. **Unused functions.** `transportSetTargetRSSI()` (RFM69) is defined but not declared or
   called anywhere; `transportSetTxPowerLevel()` exists only for RFM69 and is not part of the
   transport HAL. Either add them to the HAL for all transports or remove them.
5. **Deprecated API.** 49 items are marked deprecated or "remove for 3.0" (22 in
   `MyMessage.h`: `isAck()`, `MAX_PAYLOAD`, old getters; `MY_ESP8266_*` aliases in the gateway
   transports; old configuration names in `MyConfig.h`). The bundled examples no longer use
   the ones checked (`isAck()`, `getAck()`, `MAX_PAYLOAD`, `MY_ESP8266_*`), so they can be
   removed in a 3.0 release.
6. **Linux `bcm2835` library.** The vendored `hal/architecture/Linux/drivers/BCM` (3,900 lines)
   does not support the Raspberry Pi 5 (RP1 I/O controller). The SPIDEV driver works on all
   boards; see 6.3.

## 5. Optimization (flash, RAM, latency)

1. **Blocking delays in the transport.** `delay(hwMillis() & 0x3ff)` before find-parent and
   discovery responses and `delay(5)`/`delay(50)` before ACKs on fast gateways block the main
   loop for up to a second, during which incoming messages are not processed and radio FIFOs
   can overflow. A deferred send (timestamp + pending message) keeps the loop running.
2. **Debug strings.** There are 513 `PSTR()` format strings in core and transports. On AVR
   with debug enabled these dominate flash usage. Compact numeric event codes decoded by the
   log parser (`Logparser/` already maps the text codes) would shrink debug builds
   considerably.
3. **Floating point on AVR.** `MyMessage::set(float)`/`getString()` use `dtostrf` and pull in
   the float formatting library even for sketches that never send floats. Fixed-point
   formatting, or compiling float support only when it is used, saves several KB of flash.
4. **Message copies.** `MyMessage` (33 bytes) is copied by value in several places on the
   gateway path (echo handling, `gatewayTransportProcess()`); references avoid this.
5. **`String` in diagnostics.** `MyDiagnostics.cpp` uses Arduino `String`, which fragments the
   heap on AVR; a fixed buffer is enough.
6. **RAM routing table** is enabled only for a hard-coded list of MCUs in `MySensors.h`; derive
   it from the available RAM (`RAMEND`, linker symbols) instead of a list that has to be
   maintained.

## 6. Modernization

1. **C++ language features (C++11 is already required by the Linux build).**
   - `constexpr` constants and `enum class` for commands, payload types and internal types,
     instead of `#define`s and plain enums that convert silently to `uint8_t`.
   - `static_assert` for invariants that are currently only comments, for example
     `MAX_MESSAGE_SIZE <= 32` with encryption, `sizeof(MyMessage)`, EEPROM layout sizes.
   - Bounded buffer helpers (`std::array`, or a small span type on AVR) instead of pointer plus
     length pairs; several of the overflows fixed in #2 would have been type errors.
   - `nullptr`, `override`, scoped `using` aliases, and `const` correctness on message getters.
2. **Bit-field macros.** `BF_GET`/`BF_SET` with `*_POS`/`*_SIZE` constants describe the message
   header. Small `constexpr` accessor functions keep the exact layout but are type-checked.
3. **Linux GPIO.** `GPIO.cpp` and `interrupt.cpp` use the sysfs GPIO interface
   (`/sys/class/gpio`), which is deprecated and disabled in recent kernels and on the
   Raspberry Pi 5. Move to the GPIO character device (`libgpiod` v2), and default to the SPIDEV
   driver instead of the `bcm2835` library.
4. **Linux build.** The hand-written `configure` (744 lines of bash) and `Makefile` could be
   replaced by CMake with options mapped to the existing `MY_*` defines, which also gives
   install rules, out-of-tree builds and sanitizer builds for free. Provide a systemd unit with
   `User=`, `ProtectSystem=` and a dedicated group for the serial/SPI devices instead of
   running `mysgw` as root.
5. **New ArduinoCore-API cores.** STM32duino 3.x and the official Arduino megaAVR core (Nano
   Every) moved to the ArduinoCore-API: `attachInterrupt()` takes a `PinStatus`, `ltoa()`/
   `ultoa()` are gone (used by `MyMessage::getString()`), and `avr/pgmspace.h` moved
   (`hal/crypto/generic/drivers/AES/AES_config.h`). The library currently builds only with
   STM32duino 2.x and megaTinyCore. Supporting both needs a small compatibility layer (own
   integer formatting, mode conversion for `attachInterrupt`).
6. **Arduino platform support.** `library.properties` declares `architectures=*`, but only nine
   platforms are supported (anything else hits `#error`). List them explicitly so the IDE
   shows compatibility correctly.

## 7. Security hardening (beyond the fixes in #2)

1. **MQTT TLS falls back to insecure.** On `MY_GATEWAY_ESP8266_SECURE`, if neither a CA nor a
   fingerprint is configured, `setInsecure()` is used and the server certificate is not
   validated. Make this an explicit opt-in (`MY_MQTT_INSECURE`) and fail otherwise. The NTP
   setup there also hard-codes a +3 h offset and public NTP servers.
2. **Weak random seeds.** SAMD seeds the PRNG from `analogRead()` of a floating pin and
   platforms without `hwGetentropy` build signing nonces from `random()` XOR `millis()`. Use
   the hardware TRNG where available (SAMD51, nRF5, STM32, ESP) and document the risk
   elsewhere.
3. **Hang on failure.** The TinyGSM gateway init ends in `while (true);` on network failure;
   a watchdog reboot or retry is safer for unattended gateways.
4. **Controller-side inputs.** The serial/Ethernet/MQTT parsers are now bounded, but there is
   no authentication on the Ethernet gateway port. Document binding to localhost/VPN, or add
   an optional shared secret / TLS for the Linux gateway.
5. **Linux service runs as root.** `initscripts/mysgw.systemd` starts `mysgw` as root without
   any sandboxing. Hardening it needs the default paths moved first: the config and EEPROM
   file are written to `/etc` and the log file/pipe to `/tmp`, so `ProtectSystem=` or
   `PrivateTmp=` would break existing installs. Move them to `/var/lib/mysensors` and
   `/run/mysensors`, then add `User=`, `NoNewPrivileges=`, `ProtectSystem=strict` and device
   access through a group. `Requires=network.target` should be
   `Wants=/After=network-online.target`.
6. **Logparser third-party scripts.** `Logparser/logparser.html` loads Vue and Underscore from a
   CDN without Subresource Integrity (`integrity=` hashes); add them, or vendor the two files.

## 8. Tests, CI and tooling

1. **No unit tests.** `tests/` contains only compile-test sketches. Add host-side unit tests
   (they build on Linux with the existing Arduino shims) for the code that parses untrusted
   input: `protocolSerial2MyMessage`, `protocolMQTT2MyMessage`, `MyMultiMessage::getNext`,
   `transportProcessMessage` validation, signing verification and the OTA block handling.
   The same harness can drive libFuzzer.
2. **CI for this repository.** The CI is Jenkins configuration pointing at the upstream
   `mysensors` organisation (`.ci/`), so this repository has no automated checks. A GitHub
   Actions workflow with an `arduino-cli` compile matrix (AVR, SAMD, ESP8266, ESP32, nRF5,
   STM32), the Linux gateway build, an AddressSanitizer run (which found the
   `EthernetServer::begin()` use-after-free) and astyle/cppcheck would cover what the Jenkins
   pipeline did.
3. **Pin the formatter version.** Current astyle releases reformat files on the base branch,
   so contributors get unrelated diffs. Pin the version in `.mystools` and CI, or move to
   clang-format with a checked-in configuration.

## 9. Protocol (next major version)

1. **Signature length.** Signatures are truncated to the space left in the 32-byte frame, so a
   23-byte payload carries only one byte of HMAC (forgeable with 1/256 probability). A minimum
   signature length, or a larger frame on radios that support it, needs a protocol change.
2. **Encryption.** RF24/nRF5 encryption uses AES-128-CBC with a zero IV and no integrity
   protection; identical messages produce identical ciphertext. An AEAD mode (AES-CCM) with a
   per-message nonce is the standard fix.
3. **Header cleanups** already noted in the drivers (8-bit sequence numbers, consistent ACK
   layout) are best done together with 2.1.

## Suggested order

1. CI and host unit tests (8.1, 8.2), so refactoring can be verified.
2. Cleanup that removes code without behaviour change (4.1, 4.3, 4.4, 1.5, 1.6, 2.7).
3. Shared helpers and HAL defaults (2.5, 2.6, 3.4), then the signing merge (2.2).
4. Radio link layer (2.1) and `transportProcessMessage()` split (3.1), each behind tests.
5. Build restructuring (1.1–1.4), Linux modernization (6.3, 6.4).
6. Protocol changes and deprecated API removal (9, 4.2, 4.5) in a 3.0 release.

## Residual risks of the fixes in #2

- Nothing was run on real hardware (radios, ATSHA204A, OTA, sleep). The test sketches were
  compiled for every supported platform (AVR, megaTinyCore, SAMD, ESP8266, ESP32, nRF52,
  STM32 with STM32duino 2.12, Teensy 3.2, ASR6501) and the Linux gateway in several
  configurations. Test on real nodes before merging, in particular SX126x (new variant
  default, power clamp and 14 dBm default maximum) and ATSHA204A signing.
- ASR650x (CubeCell) seeds its PRNG from the chip ID and start-up timing only; soft signing
  nonces on that platform are weak. Using the SX1262's RNG through the radio driver would fix
  it.
- Not reviewed: vendored libraries (PJON, TinyGSM, PubSubClient, AltSoftSerial, SPIFlash,
  extEEPROM, NVM, I2CEeprom, bcm2835, the generic AES library, DigitalIO/DigitalWriteFast and
  the old RFM69 driver). All other code was reviewed.
- Behaviour changes:
  - SX126x: `MY_SX126x_VARIANT` defaults to 2 (SX1262) as documented, and transmit power is
    clamped to `MY_SX126x_MIN/MAX_POWER_LEVEL_DBM` (default maximum now 14 dBm); frames with
    CRC errors are dropped.
  - Linux: `millis()` is monotonic and starts at 0.
  - SecurityPersonalizer halts instead of storing an all-0x00/0xFF key.
  - Multi-messages are only unpacked for `C_SET` messages.
  - OTA images larger than the erased flash area (or 64K) are rejected.
  - The Linux client binds to an ephemeral source port.
  - Files created in daemon mode get permissions 0640 instead of world-writable.
