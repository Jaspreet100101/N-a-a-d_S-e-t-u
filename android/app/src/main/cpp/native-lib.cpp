#include <jni.h>
#include "audio_engine.hpp"
namespace { naad::Engine engine; }
extern "C" JNIEXPORT jint JNICALL Java_com_naadsetu_android_AudioEngine_nativeStart(JNIEnv* env, jobject, jint mode, jstring host, jstring code) {
    const char* h=env->GetStringUTFChars(host,nullptr); if(!h) return -1;
    const char* c=env->GetStringUTFChars(code,nullptr); if(!c){env->ReleaseStringUTFChars(host,h);return -1;}
    std::string hs(h), cs(c); env->ReleaseStringUTFChars(host,h);env->ReleaseStringUTFChars(code,c);
    return engine.start(mode,hs,cs);
}
extern "C" JNIEXPORT void JNICALL Java_com_naadsetu_android_AudioEngine_nativeStop(JNIEnv*, jobject) { engine.stop(); }
extern "C" JNIEXPORT jlongArray JNICALL Java_com_naadsetu_android_AudioEngine_nativeStats(JNIEnv* env, jobject) {
    const auto s = engine.stats();
    jlong values[20];
    for (int i = 0; i < 20; ++i) values[i] = static_cast<jlong>(s[i]);
    auto array = env->NewLongArray(20);
    if (array) env->SetLongArrayRegion(array, 0, 20, values);
    return array;
}
extern "C" JNIEXPORT jstring JNICALL Java_com_naadsetu_android_AudioEngine_nativeErrorText(JNIEnv* env, jobject, jint code) {
    return env->NewStringUTF(oboe::convertToText(static_cast<oboe::Result>(code)));
}
