/* Between Java and the bridge's C functions (kmbridge.h): bytes both ways. */
#include <jni.h>
#include <pthread.h>
#include <stdint.h>

#include "kmbridge.h"

/* the class with the Java half */
#ifndef KM_CLASS
#define KM_CLASS "io/github/damiankantorski/kmessaging/Bridge"
#endif

static JavaVM *s_vm;
static jclass s_class;
static jmethodID s_message;
static pthread_key_t s_attached;

/* the bridge calls on threads of its own: each is known to Java from its first
 * call until it ends */
static void detach(void *env)
{
    (void)env;
    (*s_vm)->DetachCurrentThread(s_vm);
}

static void message(void *context, const uint8_t *data, int32_t size)
{
    (void)context;
    JNIEnv *env = NULL;
    if ((*s_vm)->GetEnv(s_vm, (void **)&env, JNI_VERSION_1_6) != JNI_OK) {
        if ((*s_vm)->AttachCurrentThreadAsDaemon(s_vm, &env, NULL) != JNI_OK)
            return;
        pthread_setspecific(s_attached, env);
    }
    jbyteArray bytes = (*env)->NewByteArray(env, size);
    if (bytes) {
        (*env)->SetByteArrayRegion(env, bytes, 0, size, (const jbyte *)data);
        (*env)->CallStaticVoidMethod(env, s_class, s_message, bytes);
        /* (this thread never goes back to Java, which would free it) */
        (*env)->DeleteLocalRef(env, bytes);
    }
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionDescribe(env);
        (*env)->ExceptionClear(env);
    }
}

static jlong start(JNIEnv *env, jclass c, jbyteArray config)
{
    (void)c;
    jbyte *b = (*env)->GetByteArrayElements(env, config, NULL);
    const jlong handle = kmb_start((const uint8_t *)b, (*env)->GetArrayLength(env, config), message, NULL);
    (*env)->ReleaseByteArrayElements(env, config, b, JNI_ABORT);
    return handle;
}

static jint sendBytes(JNIEnv *env, jclass c, jlong handle, jbyteArray data)
{
    (void)c;
    jbyte *b = (*env)->GetByteArrayElements(env, data, NULL);
    const jint r = kmb_send(handle, (const uint8_t *)b, (*env)->GetArrayLength(env, data));
    (*env)->ReleaseByteArrayElements(env, data, b, JNI_ABORT);
    return r;
}

static jint stop(JNIEnv *env, jclass c, jlong handle)
{
    (void)env;
    (void)c;
    return kmb_stop(handle);
}

jint JNI_OnLoad(JavaVM *vm, void *reserved)
{
    (void)reserved;
    static const JNINativeMethod methods[] = {
        {"start", "([B)J", (void *)start}, {"send", "(J[B)I", (void *)sendBytes}, {"stop", "(J)I", (void *)stop}};
    JNIEnv *env = NULL;
    s_vm = vm;
    if ((*vm)->GetEnv(vm, (void **)&env, JNI_VERSION_1_6) != JNI_OK || pthread_key_create(&s_attached, detach) != 0)
        return JNI_ERR;
    jclass c = (*env)->FindClass(env, KM_CLASS);
    if (!c || (*env)->RegisterNatives(env, c, methods, 3) != JNI_OK)
        return JNI_ERR;
    s_class = (*env)->NewGlobalRef(env, c);
    s_message = (*env)->GetStaticMethodID(env, c, "message", "([B)V");
    return s_message ? JNI_VERSION_1_6 : JNI_ERR;
}
