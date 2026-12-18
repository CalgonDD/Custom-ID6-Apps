// JNI side of android.go: com.calgondd.id6installer.Bridge's native methods. Go returns plain-ASCII JSON, so
// NewStringUTF is safe.
#include <jni.h>
#include "_cgo_export.h"

static char *dup_string(JNIEnv *env, jstring s, const char **keep) {
    *keep = (*env)->GetStringUTFChars(env, s, 0);
    return (char *)*keep;
}

static jstring take(JNIEnv *env, char *go) {
    jstring out = (*env)->NewStringUTF(env, go);
    ID6Free(go);
    return out;
}

JNIEXPORT void JNICALL Java_com_calgondd_id6installer_Bridge_init(JNIEnv *env, jclass c, jstring dir, jstring key) {
    const char *d, *k;
    ID6Init(dup_string(env, dir, &d), dup_string(env, key, &k));
    (*env)->ReleaseStringUTFChars(env, dir, d);
    (*env)->ReleaseStringUTFChars(env, key, k);
}

JNIEXPORT void JNICALL Java_com_calgondd_id6installer_Bridge_setLocalAddrs(JNIEnv *env, jclass c, jstring csv) {
    const char *v;
    ID6SetLocalAddrs(dup_string(env, csv, &v));
    (*env)->ReleaseStringUTFChars(env, csv, v);
}

JNIEXPORT void JNICALL Java_com_calgondd_id6installer_Bridge_setNetwork(JNIEnv *env, jclass c, jlong handle) {
    ID6SetNetwork((long long)handle);
}

JNIEXPORT jstring JNICALL Java_com_calgondd_id6installer_Bridge_call(JNIEnv *env, jclass c, jstring name, jstring args) {
    const char *n, *a;
    char *r = ID6Call(dup_string(env, name, &n), dup_string(env, args, &a));
    (*env)->ReleaseStringUTFChars(env, name, n);
    (*env)->ReleaseStringUTFChars(env, args, a);
    return take(env, r);
}

JNIEXPORT jstring JNICALL Java_com_calgondd_id6installer_Bridge_nextEvent(JNIEnv *env, jclass c) {
    return take(env, ID6NextEvent());
}
