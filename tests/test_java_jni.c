// SPDX-License-Identifier: MIT
// Tests for the subject argument of the JNI bridge (bindings/java)

#include <assert.h>
#include <stdio.h>
#include <string.h>

/* With the stand-in jni.h from mocks/jni */
#include "../bindings/java/eni_jni.c"

static int null_strings, held;

static const char *get_chars(JNIEnv *env, jstring str, jboolean *is_copy)
{
    (void)env;
    (void)is_copy;
    if (!str) { null_strings++; return NULL; } /* a real JVM crashes here */
    held++;
    return str;
}

static void release_chars(JNIEnv *env, jstring str, const char *chars)
{
    (void)env;
    (void)str;
    (void)chars;
    held--;
}

int main(void)
{
    static const struct JNINativeInterface_ functions = {get_chars, release_chars};
    JNIEnv env = &functions;

    jlong handle = Java_com_eos_eni_EniSession_nativeInit(&env, NULL);
    assert(handle != 0);

    assert(Java_com_eos_eni_EniSession_nativeSetSubject(&env, NULL, handle, "S01") == ENI_OK);
    assert(strcmp(get_session(handle)->subject_id, "S01") == 0);
    assert(held == 0);

    /* setSubject(null) is an error for the caller, and no JNI call sees it */
    assert(Java_com_eos_eni_EniSession_nativeSetSubject(&env, NULL, handle, NULL) == ENI_ERR_INVALID);
    assert(null_strings == 0);
    assert(strcmp(get_session(handle)->subject_id, "S01") == 0);

    Java_com_eos_eni_EniSession_nativeDestroy(&env, NULL, handle);
    printf("[PASS] jni subject\n");
    return 0;
}
