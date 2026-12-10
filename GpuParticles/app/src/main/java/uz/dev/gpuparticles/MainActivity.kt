package uz.dev.gpuparticles

import android.app.Activity
import android.app.ActivityManager
import android.content.Context
import android.os.Build
import android.os.Bundle
import android.os.Handler
import android.os.Looper
import android.util.DisplayMetrics
import android.view.View
import android.view.WindowInsets
import android.view.WindowManager
import android.widget.Button
import android.widget.LinearLayout
import android.widget.TextView
import java.util.Locale

/**
 * Sof framework Activity — AppCompat / Material / androidx ISHLATILMAGAN.
 * Tema: @android:style/Theme.Material.NoActionBar.Fullscreen
 */
class MainActivity : Activity() {

    private lateinit var surface: ParticleView
    private lateinit var hud: LinearLayout
    private lateinit var fpsText: TextView
    private lateinit var msText: TextView
    private lateinit var countText: TextView
    private lateinit var screenText: TextView
    private lateinit var gpuText: TextView
    private lateinit var hintText: TextView
    private lateinit var errorText: TextView
    private lateinit var modeButtons: List<Button>

    private val handler = Handler(Looper.getMainLooper())
    private var gpuShown = false
    private var engineRunning = false

    private val ticker = object : Runnable {
        override fun run() {
            updateHud()
            handler.postDelayed(this, 200L)
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setContentView(R.layout.activity_main)
        window.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            val lp = window.attributes
            lp.layoutInDisplayCutoutMode =
                WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES
            window.attributes = lp
        }

        bindViews()
        applyImmersive()
        applyHudInsets()
        showScreenInfo()
        setupButtons()
        requestHighRefreshRate()

        surface.onTouchInfo = { count, x, y ->
            if (engineRunning) {
                countText.tag = if (count > 0) {
                    String.format(Locale.US, "%d barmoq · %d,%d", count, x.toInt(), y.toInt())
                } else {
                    null
                }
            }
        }

        when {
            !NativeEngine.available -> showError(getString(R.string.err_native))
            !supportsEs3() -> showError(getString(R.string.err_es3))
            else -> {
                engineRunning = true
                surface.startEngine()
                selectMode(0)
            }
        }
    }

    private fun bindViews() {
        surface = findViewById(R.id.surface)
        hud = findViewById(R.id.hud)
        fpsText = findViewById(R.id.fpsText)
        msText = findViewById(R.id.msText)
        countText = findViewById(R.id.countText)
        screenText = findViewById(R.id.screenText)
        gpuText = findViewById(R.id.gpuText)
        hintText = findViewById(R.id.hintText)
        errorText = findViewById(R.id.errorText)
        modeButtons = listOf(
            findViewById(R.id.btnGravity),
            findViewById(R.id.btnExplosion),
            findViewById(R.id.btnGalaxy)
        )
    }

    @Suppress("DEPRECATION")
    private fun applyImmersive() {
        window.decorView.systemUiVisibility = (
            View.SYSTEM_UI_FLAG_LAYOUT_STABLE
                or View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
                or View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN
                or View.SYSTEM_UI_FLAG_HIDE_NAVIGATION
                or View.SYSTEM_UI_FLAG_FULLSCREEN
                or View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY
            )
    }

    @Suppress("DEPRECATION")
    private fun applyHudInsets() {
        val pad = dp(12)
        hud.setOnApplyWindowInsetsListener { view, insets ->
            val top = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
                insets.getInsets(
                    WindowInsets.Type.systemBars() or WindowInsets.Type.displayCutout()
                ).top
            } else {
                insets.systemWindowInsetTop
            }
            view.setPadding(pad, pad + top, pad, pad)
            insets
        }
    }

    private fun setupButtons() {
        modeButtons.forEachIndexed { index, button ->
            button.setOnClickListener { selectMode(index) }
        }
        findViewById<Button>(R.id.btnReset).setOnClickListener {
            if (engineRunning) surface.resetEngine()
        }
    }

    private fun selectMode(index: Int) {
        surface.initialMode = index
        if (engineRunning) NativeEngine.nativeSetMode(index)
        modeButtons.forEachIndexed { i, button ->
            button.isSelected = (i == index)
            button.setTextColor(if (i == index) 0xFF05070C.toInt() else 0xFFE6EDF3.toInt())
        }
        hintText.setText(
            when (index) {
                1 -> R.string.hint_explosion
                2 -> R.string.hint_galaxy
                else -> R.string.hint_gravity
            }
        )
    }

    private fun updateHud() {
        if (!engineRunning) return
        val stats = NativeEngine.nativeStats()
        val fps = stats[0]
        fpsText.text = String.format(Locale.US, "%.0f", fps)
        fpsText.setTextColor(
            when {
                fps >= 55f -> 0xFF4ADE80.toInt()
                fps >= 30f -> 0xFFFBBF24.toInt()
                else -> 0xFFF87171.toInt()
            }
        )
        msText.text = String.format(Locale.US, "%.1f ms · CPU %.2f ms", stats[1], stats[2])
        val touch = countText.tag as? String
        countText.text = if (touch == null) {
            String.format(Locale.US, "%,d zarracha", stats[3].toInt())
        } else {
            String.format(Locale.US, "%,d zarracha · %s", stats[3].toInt(), touch)
        }

        if (!gpuShown) {
            val info = NativeEngine.nativeGpuInfo()
            if (info.isNotEmpty() && !info.contains("kutilmoqda")) {
                gpuText.text = info
                gpuShown = true
            }
        }
    }

    @Suppress("DEPRECATION")
    private fun showScreenInfo() {
        val size = screenSize()
        val density = resources.displayMetrics.density
        val hz = windowManager.defaultDisplay?.refreshRate ?: 60f
        screenText.text = String.format(
            Locale.US, "%d×%d px · %.2fx · %.0f Hz", size[0], size[1], density, hz
        )
    }

    @Suppress("DEPRECATION")
    private fun screenSize(): IntArray {
        return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            val bounds = windowManager.currentWindowMetrics.bounds
            intArrayOf(bounds.width(), bounds.height())
        } else {
            val metrics = DisplayMetrics()
            windowManager.defaultDisplay.getRealMetrics(metrics)
            intArrayOf(metrics.widthPixels, metrics.heightPixels)
        }
    }

    @Suppress("DEPRECATION")
    private fun requestHighRefreshRate() {
        val display = windowManager.defaultDisplay ?: return
        val modes = display.supportedModes ?: return
        if (modes.isEmpty()) return
        val size = screenSize()
        val matching = modes.filter {
            it.physicalWidth == size[0] && it.physicalHeight == size[1]
        }
        val pool = if (matching.isNotEmpty()) matching else modes.toList()
        val best = pool.maxByOrNull { it.refreshRate } ?: return
        val lp = window.attributes
        lp.preferredDisplayModeId = best.modeId
        window.attributes = lp
    }

    private fun supportsEs3(): Boolean {
        val manager = getSystemService(Context.ACTIVITY_SERVICE) as ActivityManager
        val version = manager.deviceConfigurationInfo.reqGlEsVersion
        return version >= 0x00030000 || version == 0
    }

    private fun showError(message: String) {
        engineRunning = false
        errorText.text = message
        errorText.visibility = View.VISIBLE
        surface.visibility = View.GONE
        fpsText.text = "—"
    }

    private fun dp(value: Int): Int =
        (value * resources.displayMetrics.density).toInt()

    override fun onResume() {
        super.onResume()
        applyImmersive()
        surface.resumeRendering()
        if (engineRunning) handler.post(ticker)
    }

    override fun onPause() {
        handler.removeCallbacks(ticker)
        surface.pauseRendering()
        super.onPause()
    }

    override fun onDestroy() {
        handler.removeCallbacks(ticker)
        surface.releaseEngine()
        super.onDestroy()
    }

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        if (hasFocus) applyImmersive()
    }
}
