package uz.dev.gpuparticles

import android.annotation.SuppressLint
import android.content.Context
import android.opengl.GLSurfaceView
import android.util.AttributeSet
import android.view.MotionEvent
import javax.microedition.khronos.egl.EGLConfig
import javax.microedition.khronos.opengles.GL10

/**
 * OpenGL ES 3.0 yuzasi. Barcha GL chaqiruvlari GL oqimida.
 * MUHIM: onResume/onPause/queueEvent faqat setRenderer() dan keyin chaqiriladi,
 * aks holda GLSurfaceView ichida NullPointerException bo'ladi.
 */
class ParticleView @JvmOverloads constructor(
    context: Context,
    attrs: AttributeSet? = null
) : GLSurfaceView(context, attrs), GLSurfaceView.Renderer {

    private var started = false

    /** Renderer yaratilganda qo'llaniladigan rejim (UI tanlovi bilan sinxron). */
    var initialMode: Int = 0

    /** (barmoqlar soni, x, y) — UI oqimida chaqiriladi. */
    var onTouchInfo: ((Int, Float, Float) -> Unit)? = null

    fun startEngine() {
        if (started || !NativeEngine.available) return
        started = true
        setEGLContextClientVersion(3)
        setEGLConfigChooser(8, 8, 8, 8, 16, 0)
        preserveEGLContextOnPause = true
        setRenderer(this)
        renderMode = RENDERMODE_CONTINUOUSLY
    }

    fun resumeRendering() {
        if (started) onResume()
    }

    fun pauseRendering() {
        if (started) onPause()
    }

    fun resetEngine() {
        if (started) queueEvent { NativeEngine.nativeReset() }
    }

    fun releaseEngine() {
        if (started) queueEvent { NativeEngine.nativeDestroy() }
    }

    override fun onSurfaceCreated(gl: GL10?, config: EGLConfig?) {
        NativeEngine.nativeInit(width.coerceAtLeast(1), height.coerceAtLeast(1))
        NativeEngine.nativeSetMode(initialMode)
    }

    override fun onSurfaceChanged(gl: GL10?, width: Int, height: Int) {
        NativeEngine.nativeResize(width.coerceAtLeast(1), height.coerceAtLeast(1))
    }

    override fun onDrawFrame(gl: GL10?) {
        NativeEngine.nativeDrawFrame()
    }

    @SuppressLint("ClickableViewAccessibility")
    override fun onTouchEvent(event: MotionEvent): Boolean {
        if (!started) return false
        when (event.actionMasked) {
            MotionEvent.ACTION_DOWN, MotionEvent.ACTION_POINTER_DOWN -> {
                val i = event.actionIndex
                push(0, event.getPointerId(i), event.getX(i), event.getY(i))
                onTouchInfo?.invoke(event.pointerCount, event.getX(i), event.getY(i))
            }

            MotionEvent.ACTION_MOVE -> {
                for (i in 0 until event.pointerCount) {
                    push(1, event.getPointerId(i), event.getX(i), event.getY(i))
                }
                onTouchInfo?.invoke(event.pointerCount, event.x, event.y)
            }

            MotionEvent.ACTION_UP, MotionEvent.ACTION_POINTER_UP -> {
                val i = event.actionIndex
                push(2, event.getPointerId(i), event.getX(i), event.getY(i))
                onTouchInfo?.invoke(event.pointerCount - 1, event.getX(i), event.getY(i))
            }

            MotionEvent.ACTION_CANCEL -> {
                queueEvent { NativeEngine.nativeTouch(3, 0, 0f, 0f) }
                onTouchInfo?.invoke(0, 0f, 0f)
            }
        }
        return true
    }

    private fun push(action: Int, id: Int, x: Float, y: Float) {
        queueEvent { NativeEngine.nativeTouch(action, id, x, y) }
    }
}
