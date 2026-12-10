package uz.dev.gpuparticles

import android.util.Log

/**
 * JNI ko'prigi.
 * Sinf: uz.dev.gpuparticles.NativeEngine  ->  Java_uz_dev_gpuparticles_NativeEngine_<nom>
 * Kutubxona: native-lib  ->  libnative-lib.so  (CMake target: native-lib)
 *
 * Oqim qoidalari:
 *  GL oqimi: nativeInit, nativeResize, nativeDrawFrame, nativeTouch, nativeReset, nativeDestroy
 *  UI oqimi: nativeSetMode, nativeSetPaused, nativeStats, nativeGpuInfo  (C++ tomonda atomic/mutex)
 */
object NativeEngine {

    private const val TAG = "NativeEngine"

    /** Kutubxona yuklanmasa ilova yiqilmaydi — UI xabar ko'rsatadi. */
    val available: Boolean = try {
        System.loadLibrary("native-lib")
        true
    } catch (t: Throwable) {
        Log.e(TAG, "libnative-lib.so yuklanmadi", t)
        false
    }

    external fun nativeInit(width: Int, height: Int)
    external fun nativeResize(width: Int, height: Int)
    external fun nativeDrawFrame()

    /** action: 0 = down, 1 = move, 2 = up, 3 = cancel */
    external fun nativeTouch(action: Int, pointerId: Int, x: Float, y: Float)

    /** 0 = Gravitatsiya, 1 = Portlash, 2 = 3D Galaktika */
    external fun nativeSetMode(mode: Int)
    external fun nativeSetPaused(paused: Boolean)
    external fun nativeReset()

    /** [fps, frameMs, cpuMs, activeParticles, mode] */
    external fun nativeStats(): FloatArray
    external fun nativeGpuInfo(): String
    external fun nativeDestroy()
}
