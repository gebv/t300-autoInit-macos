// Process-local adapter for ReRBR's SDL Darwin constant-force backend.
#include <CoreFoundation/CoreFoundation.h>
#include <ForceFeedback/ForceFeedback.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/hid/IOHIDLib.h>
#include <IOKit/hid/IOHIDKeys.h>
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { VENDOR = 0x044f, PRODUCT = 0xb66e, REPORT = 0x60, SLOT = 1,
       WIRE_LIMIT = 16383 * 85 / 100, CHUNK_MS = 80, REFRESH_MS = 15, UNCHANGED_MS = 250 };
typedef uint8_t Packet[64];

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct {
    IOHIDDeviceRef hid;
    bool effect, playing, paused, actuators;
    int magnitude;
    UInt32 gain;
    uint64_t changed, last_sent, expires, sends;
    int peak;
} wheel;
static char effect_token;

#define DEVICE ((FFDeviceObjectReference)(void *)&wheel)
#define EFFECT ((FFEffectObjectReference)(void *)&effect_token)

// dyld leaves calls from the image containing the interpose table bound to the original library.
#define FORWARD(api, ...) return api(__VA_ARGS__)
#define INTERPOSE(replacement, original) \
    __attribute__((used, section("__DATA,__interpose"))) \
    static const struct { const void *new_fn, *old_fn; } bind_##original = { \
        (const void *)(uintptr_t)&replacement, (const void *)(uintptr_t)&original \
    }

static bool enabled(void)
{
    const char *value = getenv("RERBR_T300_FFB");
    return value && strcmp(value, "1") == 0;
}

static uint64_t now_ms(void)
{
    return clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1000000;
}

static bool id_matches(io_service_t service, CFStringRef key, int expected)
{
    CFTypeRef property = IORegistryEntryCreateCFProperty(service, key, kCFAllocatorDefault, 0);
    if (!property)
        return false;
    int value = 0;
    bool match = CFGetTypeID(property) == CFNumberGetTypeID() &&
        CFNumberGetValue(property, kCFNumberIntType, &value) && value == expected;
    CFRelease(property);
    return match;
}

static bool target(io_service_t service)
{
    return enabled() && service != IO_OBJECT_NULL &&
        id_matches(service, CFSTR(kIOHIDVendorIDKey), VENDOR) &&
        id_matches(service, CFSTR(kIOHIDProductIDKey), PRODUCT);
}

static HRESULT send_packet(const Packet packet)
{
    if (!wheel.hid)
        return FFERR_DEVICERELEASED;
    IOReturn result = IOHIDDeviceSetReport(wheel.hid, kIOHIDReportTypeOutput,
                                          REPORT, packet, sizeof(Packet));
    if (result != kIOReturnSuccess) {
        fprintf(stderr, "t300-ffb: HID output failed: 0x%08x\n", (unsigned)result);
        return FFERR_UNPLUGGED;
    }
    return FF_OK;
}

static HRESULT stop_locked(void)
{
    if (!wheel.playing)
        return FF_OK;
    const Packet stop = {REPORT, 0, SLOT, 0x89, 0};
    HRESULT result = send_packet(stop);
    if (result == FF_OK) {
        wheel.playing = false;
        wheel.expires = 0;
    }
    return result;
}

static void close_locked(void)
{
    (void)stop_locked();
    const Packet close = {REPORT, 1, 0};
    (void)send_packet(close);
    IOHIDDeviceClose(wheel.hid, kIOHIDOptionsTypeNone);
    CFRelease(wheel.hid);
    fprintf(stderr, "t300-ffb: session closed; %llu finite refreshes, peak wire magnitude %d\n",
            (unsigned long long)wheel.sends, wheel.peak);
    memset(&wheel, 0, sizeof wheel);
}

static HRESULT open_locked(io_service_t service)
{
    if (wheel.hid)
        return FFERR_DEVICEFULL;
    IOHIDDeviceRef hid = IOHIDDeviceCreate(kCFAllocatorDefault, service);
    if (!hid)
        return FFERR_NOINTERFACE;
    if (IOHIDDeviceOpen(hid, kIOHIDOptionsTypeNone) != kIOReturnSuccess) {
        CFRelease(hid);
        return FFERR_NOINTERFACE;
    }
    wheel.hid = hid;
    const Packet open = {REPORT, 1, 5};
    const Packet clear = {REPORT, 0, SLOT, 0x89, 0};
    const Packet gain = {REPORT, 2, 0xff};
    HRESULT result = send_packet(open);
    if (result == FF_OK)
        result = send_packet(clear);
    if (result == FF_OK) {
        nanosleep(&(const struct timespec){.tv_nsec = 50000000}, NULL);
        result = send_packet(gain);
    }
    if (result != FF_OK) {
        close_locked();
        return result;
    }
    nanosleep(&(const struct timespec){.tv_nsec = 50000000}, NULL);
    wheel.gain = 10000;
    fprintf(stderr, "t300-ffb: native T300RS 044f:b66e open; force ceiling 85%%\n");
    return FF_OK;
}

static HRESULT play_locked(void)
{
    if (!wheel.hid || !wheel.effect)
        return FFERR_NOTINITIALIZED;
    uint64_t now = now_ms();
    if (wheel.paused || !wheel.actuators || wheel.magnitude == 0 ||
        now - wheel.changed >= UNCHANGED_MS || wheel.gain == 0)
        return stop_locked();
    if (wheel.playing && now - wheel.last_sent < REFRESH_MS)
        return FF_OK;

    int magnitude = wheel.magnitude * WIRE_LIMIT / 10000;
    magnitude = magnitude * (int)wheel.gain / 10000;
    if (!magnitude)
        return stop_locked();
    uint16_t wire = (uint16_t)(int16_t)magnitude;
    uint64_t remaining = UNCHANGED_MS - (now - wheel.changed);
    uint8_t duration = remaining < CHUNK_MS ? (uint8_t)remaining : CHUNK_MS;
    const Packet upload = {REPORT, 0, SLOT, 0x6a, (uint8_t)wire, (uint8_t)(wire >> 8),
                           0, 0, 0, 0, 0, 0, 0, 0, 0, 0x4f, duration, 0,
                           0, 0, 0, 0, 0, 0xff, 0xff};
    const Packet play = {REPORT, 0, SLOT, 0x89, 0x41, 1, 0};
    HRESULT result = send_packet(upload);
    if (result == FF_OK) {
        wheel.playing = true;
        result = send_packet(play);
    }
    if (result != FF_OK) {
        (void)stop_locked();
        wheel.actuators = false;
        return result;
    }
    wheel.last_sent = now_ms();
    wheel.expires = wheel.last_sent + duration;
    if (wheel.sends++ == 0)
        fprintf(stderr, "t300-ffb: first nonzero game force sent (wire level %d)\n", magnitude);
    if (abs(magnitude) > wheel.peak)
        wheel.peak = abs(magnitude);
    return FF_OK;
}

static HRESULT set_magnitude_locked(const FFEFFECT *effect)
{
    if (!effect || effect->dwSize != sizeof(*effect) ||
        effect->cbTypeSpecificParams != sizeof(FFCONSTANTFORCE) ||
        !effect->lpvTypeSpecificParams || effect->cAxes != 1)
        return FFERR_INVALIDPARAM;
    LONG magnitude = ((const FFCONSTANTFORCE *)effect->lpvTypeSpecificParams)->lMagnitude;
    if (magnitude > 10000)
        magnitude = 10000;
    if (magnitude < -10000)
        magnitude = -10000;
    if (wheel.magnitude != magnitude) {
        wheel.magnitude = (int)magnitude;
        wheel.changed = now_ms();
    }
    return magnitude == 0 ? stop_locked() : FF_OK;
}

static HRESULT shim_identify(io_service_t service)
{
    if (target(service))
        return FF_OK;
    FORWARD(FFIsForceFeedback, service);
}
INTERPOSE(shim_identify, FFIsForceFeedback);

static HRESULT shim_open(io_service_t service, FFDeviceObjectReference *device)
{
    if (!target(service))
        FORWARD(FFCreateDevice, service, device);
    if (!device)
        return FFERR_INVALIDPARAM;
    pthread_mutex_lock(&lock);
    HRESULT result = open_locked(service);
    if (result == FF_OK)
        *device = DEVICE;
    pthread_mutex_unlock(&lock);
    return result;
}
INTERPOSE(shim_open, FFCreateDevice);

static HRESULT shim_close(FFDeviceObjectReference device)
{
    if (device != DEVICE)
        FORWARD(FFReleaseDevice, device);
    pthread_mutex_lock(&lock);
    bool present = wheel.hid != NULL;
    if (present)
        close_locked();
    pthread_mutex_unlock(&lock);
    return present ? FF_OK : FFERR_DEVICERELEASED;
}
INTERPOSE(shim_close, FFReleaseDevice);

static HRESULT shim_capabilities(FFDeviceObjectReference device, FFCAPABILITIES *caps)
{
    if (device != DEVICE)
        FORWARD(FFDeviceGetForceFeedbackCapabilities, device, caps);
    if (!caps)
        return FFERR_INVALIDPARAM;
    memset(caps, 0, sizeof(*caps));
    caps->supportedEffects = FFCAP_ET_CONSTANTFORCE;
    caps->numFfAxes = 1;
    caps->ffAxes[0] = FFJOFS_X;
    caps->storageCapacity = 1;
    caps->playbackCapacity = 1;
    return FF_OK;
}
INTERPOSE(shim_capabilities, FFDeviceGetForceFeedbackCapabilities);

static HRESULT shim_get_property(FFDeviceObjectReference device, FFProperty prop,
                                 void *value, IOByteCount size)
{
    if (device != DEVICE)
        FORWARD(FFDeviceGetForceFeedbackProperty, device, prop, value, size);
    if (prop != FFPROP_FFGAIN)
        return FFERR_UNSUPPORTED;
    if (!value || size != sizeof(UInt32))
        return FFERR_INVALIDPARAM;
    pthread_mutex_lock(&lock);
    *(UInt32 *)value = wheel.gain;
    pthread_mutex_unlock(&lock);
    return FF_OK;
}
INTERPOSE(shim_get_property, FFDeviceGetForceFeedbackProperty);

static HRESULT shim_set_property(FFDeviceObjectReference device, FFProperty prop, void *value)
{
    if (device != DEVICE)
        FORWARD(FFDeviceSetForceFeedbackProperty, device, prop, value);
    if (prop != FFPROP_FFGAIN)
        return FFERR_UNSUPPORTED;
    if (!value || *(const UInt32 *)value > 10000)
        return FFERR_INVALIDPARAM;
    pthread_mutex_lock(&lock);
    wheel.gain = *(const UInt32 *)value;
    HRESULT result = wheel.gain ? FF_OK : stop_locked();
    pthread_mutex_unlock(&lock);
    return result;
}
INTERPOSE(shim_set_property, FFDeviceSetForceFeedbackProperty);

static HRESULT shim_command(FFDeviceObjectReference device, FFCommandFlag command)
{
    if (device != DEVICE)
        FORWARD(FFDeviceSendForceFeedbackCommand, device, command);
    pthread_mutex_lock(&lock);
    HRESULT result = FF_OK;
    switch (command) {
    case FFSFFC_RESET:
        wheel.actuators = false;
        wheel.paused = false;
        wheel.magnitude = 0;
        result = stop_locked();
        break;
    case FFSFFC_STOPALL:
        wheel.magnitude = 0;
        result = stop_locked();
        break;
    case FFSFFC_SETACTUATORSOFF:
        wheel.actuators = false;
        result = stop_locked();
        break;
    case FFSFFC_SETACTUATORSON:
        wheel.actuators = true;
        break;
    case FFSFFC_PAUSE:
        wheel.paused = true;
        result = stop_locked();
        break;
    case FFSFFC_CONTINUE:
        wheel.paused = false;
        wheel.magnitude = 0;
        break;
    default:
        result = FFERR_UNSUPPORTED;
        break;
    }
    pthread_mutex_unlock(&lock);
    return result;
}
INTERPOSE(shim_command, FFDeviceSendForceFeedbackCommand);

static HRESULT shim_create_effect(FFDeviceObjectReference device, CFUUIDRef type,
                                  FFEFFECT *definition, FFEffectObjectReference *effect)
{
    if (device != DEVICE)
        FORWARD(FFDeviceCreateEffect, device, type, definition, effect);
    if (!effect || !type || !CFEqual(type, kFFEffectType_ConstantForce_ID))
        return FFERR_EFFECTTYPENOTSUPPORTED;
    pthread_mutex_lock(&lock);
    HRESULT result = wheel.effect ? FFERR_DEVICEFULL : set_magnitude_locked(definition);
    if (result == FF_OK) {
        wheel.effect = true;
        *effect = EFFECT;
    }
    pthread_mutex_unlock(&lock);
    return result;
}
INTERPOSE(shim_create_effect, FFDeviceCreateEffect);

static HRESULT shim_release_effect(FFDeviceObjectReference device, FFEffectObjectReference effect)
{
    if (device != DEVICE)
        FORWARD(FFDeviceReleaseEffect, device, effect);
    if (effect != EFFECT)
        return FFERR_INVALIDPARAM;
    pthread_mutex_lock(&lock);
    HRESULT result = stop_locked();
    wheel.effect = false;
    wheel.magnitude = 0;
    pthread_mutex_unlock(&lock);
    return result;
}
INTERPOSE(shim_release_effect, FFDeviceReleaseEffect);

static HRESULT shim_update(FFEffectObjectReference effect, FFEFFECT *params, FFEffectParameterFlag flags)
{
    if (effect != EFFECT)
        FORWARD(FFEffectSetParameters, effect, params, flags);
    pthread_mutex_lock(&lock);
    HRESULT result = FF_OK;
    if (!wheel.effect)
        result = FFERR_NOTINITIALIZED;
    else if (flags & FFEP_TYPESPECIFICPARAMS)
        result = set_magnitude_locked(params);
    pthread_mutex_unlock(&lock);
    return result;
}
INTERPOSE(shim_update, FFEffectSetParameters);

static HRESULT shim_play(FFEffectObjectReference effect, UInt32 count, FFEffectStartFlag flags)
{
    if (effect != EFFECT)
        FORWARD(FFEffectStart, effect, count, flags);
    if (count != 1 || flags != 0)
        return FFERR_UNSUPPORTED;
    pthread_mutex_lock(&lock);
    HRESULT result = play_locked();
    pthread_mutex_unlock(&lock);
    return result;
}
INTERPOSE(shim_play, FFEffectStart);

static HRESULT shim_stop(FFEffectObjectReference effect)
{
    if (effect != EFFECT)
        FORWARD(FFEffectStop, effect);
    pthread_mutex_lock(&lock);
    HRESULT result = stop_locked();
    wheel.magnitude = 0;
    pthread_mutex_unlock(&lock);
    return result;
}
INTERPOSE(shim_stop, FFEffectStop);

static HRESULT shim_status(FFEffectObjectReference effect, FFEffectStatusFlag *flags)
{
    if (effect != EFFECT)
        FORWARD(FFEffectGetEffectStatus, effect, flags);
    if (!flags)
        return FFERR_INVALIDPARAM;
    pthread_mutex_lock(&lock);
    *flags = wheel.playing && now_ms() < wheel.expires ? FFEGES_PLAYING : 0;
    pthread_mutex_unlock(&lock);
    return FF_OK;
}
INTERPOSE(shim_status, FFEffectGetEffectStatus);
