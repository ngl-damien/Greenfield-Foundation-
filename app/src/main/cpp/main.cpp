#include <android_native_app_glue.h>
#include <jni.h>
#include <android/log.h>
#include <android/native_window.h>
#include <android/input.h>
#include <algorithm>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <string>

#define LOG_TAG "NGL-GREENFIELD"
#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, LOG_TAG, __VA_ARGS__)

namespace {
std::atomic<bool> g_store_ready{false};
std::atomic<bool> g_last_event_saved{false};

constexpr uint32_t BG = 0xFF0C0D0B;
constexpr uint32_t PANEL = 0xFF141512;
constexpr uint32_t INK = 0xFFE8E6DC;
constexpr uint32_t MUTED = 0xFF9AA39A;
constexpr uint32_t LINE = 0xFF394039;
constexpr uint32_t ACCENT = 0xFFC5CDD4;

const uint8_t* glyph(char c) {
    static const uint8_t blank[7] = {};
    static const uint8_t letters[26][7] = {
        {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{14,17,16,16,16,17,14},
        {30,17,17,17,17,17,30},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},
        {14,17,16,23,17,17,15},{17,17,17,31,17,17,17},{14,4,4,4,4,4,14},
        {7,2,2,2,18,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
        {17,27,21,21,17,17,17},{17,25,21,19,17,17,17},{14,17,17,17,17,17,14},
        {30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},
        {15,16,16,14,1,1,30},{31,4,4,4,4,4,4},{17,17,17,17,17,17,14},
        {17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
        {17,17,10,4,4,4,4},{31,1,2,4,8,16,31}
    };
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    if (c >= 'A' && c <= 'Z') return letters[c - 'A'];
    static const uint8_t dash[7] = {0,0,0,31,0,0,0};
    static const uint8_t colon[7] = {0,4,4,0,4,4,0};
    static const uint8_t dot[7] = {0,0,0,0,0,12,12};
    static const uint8_t zero[7] = {14,17,19,21,25,17,14};
    static const uint8_t one[7] = {4,12,4,4,4,4,14};
    static const uint8_t two[7] = {14,17,1,2,4,8,31};
    static const uint8_t three[7] = {30,1,1,14,1,1,30};
    if (c == '-') return dash;
    if (c == ':') return colon;
    if (c == '.') return dot;
    if (c == '0') return zero;
    if (c == '1') return one;
    if (c == '2') return two;
    if (c == '3') return three;
    return blank;
}

struct Surface {
    uint32_t* pixels = nullptr;
    int width = 0, height = 0, stride = 0;
    void rect(int x, int y, int w, int h, uint32_t color) {
        const int x0 = std::max(0, x), y0 = std::max(0, y);
        const int x1 = std::min(width, x + w), y1 = std::min(height, y + h);
        for (int py = y0; py < y1; ++py)
            std::fill(pixels + py * stride + x0, pixels + py * stride + x1, color);
    }
    void text(int x, int y, const std::string& value, int scale, uint32_t color) {
        int cursor = x;
        for (char c : value) {
            const uint8_t* rows = glyph(c);
            for (int gy = 0; gy < 7; ++gy)
                for (int gx = 0; gx < 5; ++gx)
                    if (rows[gy] & (1 << (4 - gx)))
                        rect(cursor + gx * scale, y + gy * scale, scale, scale, color);
            cursor += 6 * scale;
        }
    }
};

bool record_navigation(android_app* app, const char* screen) {
    if (!app || !app->activity || !app->activity->vm || !app->activity->clazz) return false;
    JavaVM* vm = app->activity->vm;
    JNIEnv* env = nullptr;
    bool detach = false;
    const jint state = vm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
    if (state == JNI_EDETACHED) {
        if (vm->AttachCurrentThread(&env, nullptr) != JNI_OK) return false;
        detach = true;
    } else if (state != JNI_OK) {
        return false;
    }

    bool saved = false;
    jclass activityClass = env->GetObjectClass(app->activity->clazz);
    jmethodID method = activityClass
            ? env->GetMethodID(activityClass, "recordNavigation", "(Ljava/lang/String;)Z")
            : nullptr;
    if (env->ExceptionCheck()) env->ExceptionClear();
    jstring screenValue = method ? env->NewStringUTF(screen) : nullptr;
    if (method && screenValue) {
        const jboolean result = env->CallBooleanMethod(
                app->activity->clazz, method, screenValue);
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
        } else {
            saved = result == JNI_TRUE;
        }
    }
    if (screenValue) env->DeleteLocalRef(screenValue);
    if (activityClass) env->DeleteLocalRef(activityClass);
    if (detach) vm->DetachCurrentThread();
    return saved;
}

void draw(android_app* app, int page) {
    if (!app->window) return;
    ANativeWindow_Buffer buffer{};
    if (ANativeWindow_lock(app->window, &buffer, nullptr) != 0) return;
    Surface s{static_cast<uint32_t*>(buffer.bits), buffer.width, buffer.height,
              buffer.stride};
    s.rect(0, 0, s.width, s.height, BG);
    const int unit = std::max(1, std::min(s.width / 180, s.height / 320));
    const int pad = 12 * unit;
    s.rect(0, 0, s.width, 58 * unit, PANEL);
    s.text(pad, 12 * unit, "NO GAS LABS", 2 * unit, INK);
    s.text(pad, 34 * unit, "GREENFIELD / FOUNDER WORKSPACE", unit, MUTED);
    s.rect(pad, 72 * unit, s.width - 2 * pad, 1 * unit, LINE);

    const char* titles[] = {"FOUNDER CHAMBER", "EVIDENCE ARCHIVE", "AI WORKBENCH"};
    const char* details[] = {
        "LOCAL FOUNDATION / STAGE 1",
        "RECORDS AND PROVENANCE",
        "HOSTED INFERENCE / NOT CONNECTED"
    };
    const int cardY = 92 * unit;
    const int cardH = 68 * unit;
    for (int i = 0; i < 3; ++i) {
        const int y = cardY + i * (cardH + 10 * unit);
        s.rect(pad, y, s.width - 2 * pad, cardH, PANEL);
        s.rect(pad, y, 3 * unit, cardH, i == page ? ACCENT : LINE);
        s.text(pad + 12 * unit, y + 12 * unit, titles[i], unit, i == page ? INK : MUTED);
        s.text(pad + 12 * unit, y + 34 * unit, details[i], std::max(1, unit / 2), MUTED);
    }
    const int footerY = s.height - 54 * unit;
    s.rect(0, footerY, s.width, 54 * unit, PANEL);
    s.text(pad, footerY + 10 * unit, "FOUNDATION BUILD 0.1.0", unit, MUTED);
    const char* storeStatus = !g_store_ready.load() ? "STORE UNAVAILABLE"
            : (g_last_event_saved.load() ? "STORE READY - EVENT SAVED" : "STORE READY - EMPTY");
    s.text(pad, footerY + 28 * unit, storeStatus, unit, ACCENT);
    ANativeWindow_unlockAndPost(app->window);
}

int32_t handle_input(android_app* app, AInputEvent* event) {
    if (!app->window) return 0;
    if (AInputEvent_getType(event) != AINPUT_EVENT_TYPE_MOTION ||
        AMotionEvent_getAction(event) != AMOTION_EVENT_ACTION_UP) return 0;
    const float y = AMotionEvent_getY(event, 0);
    const int h = ANativeWindow_getHeight(app->window);
    const int unit = std::max(1, std::min(ANativeWindow_getWidth(app->window) / 180, h / 320));
    const int top = 92 * unit;
    const int step = 78 * unit;
    const int index = static_cast<int>((y - top) / step);
    if (index >= 0 && index < 3 && y >= top) {
        static const char* screens[] = {
            "FOUNDER_CHAMBER", "EVIDENCE_ARCHIVE", "AI_WORKBENCH"
        };
        app->userData = reinterpret_cast<void*>(static_cast<intptr_t>(index));
        const bool saved = g_store_ready.load() && record_navigation(app, screens[index]);
        if (!saved) g_store_ready.store(false);
        g_last_event_saved.store(saved);
        draw(app, index);
    }
    return 1;
}
}

extern "C" JNIEXPORT void JNICALL
Java_com_nogaslabs_greenfield_GreenfieldActivity_nativeSetStoreReady(
        JNIEnv*, jclass, jboolean ready) {
    g_store_ready.store(ready == JNI_TRUE);
    if (!ready) g_last_event_saved.store(false);
}

void android_main(android_app* app) {
    app->onInputEvent = handle_input;
    app->userData = nullptr;
    app->onAppCmd = [](android_app* state, int32_t cmd) {
        if (cmd == APP_CMD_INIT_WINDOW) {
            const int p = static_cast<int>(reinterpret_cast<intptr_t>(state->userData));
            draw(state, p);
        }
    };
    LOGI("Greenfield native shell started");
    while (true) {
        int events = 0;
        android_poll_source* source = nullptr;
        const int ident = ALooper_pollOnce(-1, nullptr, &events,
                                           reinterpret_cast<void**>(&source));
        if (ident >= 0 && source) source->process(app, source);
        if (app->destroyRequested) break;
    }
}
