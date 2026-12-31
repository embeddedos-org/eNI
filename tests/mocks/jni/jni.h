// SPDX-License-Identifier: MIT
// Copyright (c) 2026 EoS Project
// Stand-in for the parts of jni.h that bindings/java/eni_jni.c uses, so that
// the bridge can be tested without a JDK. A test supplies the function table.

#ifndef ENI_MOCK_JNI_H
#define ENI_MOCK_JNI_H

#include <stdint.h>

#define JNIEXPORT
#define JNICALL

typedef int32_t     jint;
typedef int64_t     jlong;
typedef uint8_t     jboolean;
typedef void       *jclass;
typedef const char *jstring;

struct JNINativeInterface_;
typedef const struct JNINativeInterface_ *JNIEnv;

struct JNINativeInterface_ {
    const char *(*GetStringUTFChars)(JNIEnv *env, jstring str, jboolean *is_copy);
    void        (*ReleaseStringUTFChars)(JNIEnv *env, jstring str, const char *chars);
};

#endif /* ENI_MOCK_JNI_H */
