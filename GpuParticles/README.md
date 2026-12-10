# GpuParticles — Kotlin (UI) + C++ (OpenGL ES 3.0 / JNI / NDK)

50 000 nurli zarracha, 3D fazoviy oqim, multi-touch gravitatsiya / girdob / portlash.
UI: faqat `android.app.Activity` + `@android:style/Theme.Material.NoActionBar.Fullscreen`.
Tashqi kutubxona (AppCompat, Material, androidx) **umuman ishlatilmagan**.

## Aniq versiyalar
Gradle 8.7 · AGP 8.5.2 · Kotlin 2.0.21 · JDK 17 · compileSdk 34 · minSdk 24 · targetSdk 34
NDK 26.3.11579264 · CMake 3.22.1 · ABI: arm64-v8a, armeabi-v7a, x86_64

## GitHub Actions
`.github/workflows/android.yml` push bilan ishga tushadi:
JDK 17 -> Android SDK -> sdkmanager (platform 34, build-tools 34.0.0, NDK, CMake) -> Gradle 8.7 -> `assembleDebug`.
Natija: Artifacts -> `GpuParticles-debug-apk` (debug kalit bilan imzolangan, darhol o'rnatiladi).
`gradlew` va `gradle-wrapper.jar` repoda YO'Q — CI `gradle` ni to'g'ridan-to'g'ri ishlatadi.

## Lokal qurish
1. JDK 17 (JAVA_HOME), Android SDK, `ndk;26.3.11579264`, `cmake;3.22.1`, `platforms;android-34`.
2. `gradle wrapper --gradle-version 8.7`
3. `./gradlew assembleDebug`
4. APK: `app/build/outputs/apk/debug/app-debug.apk`

## JNI shartnomasi (har bir harf tekshirilgan)
Kotlin: `uz.dev.gpuparticles.NativeEngine` (object) -> `System.loadLibrary("native-lib")`
C++:    `Java_uz_dev_gpuparticles_NativeEngine_<nom>`

| Kotlin external | JNI symbol |
|---|---|
| nativeInit(Int,Int) | Java_uz_dev_gpuparticles_NativeEngine_nativeInit |
| nativeResize(Int,Int) | Java_uz_dev_gpuparticles_NativeEngine_nativeResize |
| nativeDrawFrame() | Java_uz_dev_gpuparticles_NativeEngine_nativeDrawFrame |
| nativeTouch(Int,Int,Float,Float) | Java_uz_dev_gpuparticles_NativeEngine_nativeTouch |
| nativeSetMode(Int) | Java_uz_dev_gpuparticles_NativeEngine_nativeSetMode |
| nativeSetPaused(Boolean) | Java_uz_dev_gpuparticles_NativeEngine_nativeSetPaused |
| nativeReset() | Java_uz_dev_gpuparticles_NativeEngine_nativeReset |
| nativeStats(): FloatArray | Java_uz_dev_gpuparticles_NativeEngine_nativeStats |
| nativeGpuInfo(): String | Java_uz_dev_gpuparticles_NativeEngine_nativeGpuInfo |
| nativeDestroy() | Java_uz_dev_gpuparticles_NativeEngine_nativeDestroy |

## Rejimler
- **GRAVITATSIYA**: pastga tortishish (14 m/s²), pol/devordan sakrash (restitutsiya 0.55),
  barmoq = tortishish qudug'i + girdob, ikkinchi barmoq = itarish.
- **PORTLASH**: har bir tegishda radial zarba to'lqini (impuls 1/d², cap 90),
  ushlab turilganda itarish; barmoq bo'lmasa har 2.6 s da avtomatik portlash.
- **3D GALAKTIKA**: 2 spiral yengli disk, markaziy 260/r² tortishish, differensial aylanish,
  disk tekisligiga yassilash, barmoq orbitalarni buzadi.

## Unumdorlik arxitekturasi
- SoA (struct-of-arrays) -> clang avto-vektorizatsiya (NEON), `-O3 -ffast-math -funroll-loops`.
- 4096 yozuvli LUT `sin` (chiziqli interpolyatsiya) — oqim maydoni uchun trig deyarli bepul.
- Oqim maydoni divergence-free: ax=f(y), ay=f(z), az=f(x) (∂/∂x(ax)=0 ...).
- 50 000 zarracha = **1 ta draw call** (`glDrawArrays(GL_POINTS)`), 1 VAO + 1 dinamik VBO.
- Additive blending `glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE)`, depth butunlay o'chirilgan.
- `discard` YO'Q (Mali/PowerVR early-z ni o'ldirmaydi), yumshoq glow polinom bilan.
- `gl_PointSize` GPU ning `GL_ALIASED_POINT_SIZE_RANGE` chegarasida clamp qilinadi.
- Tezlik -> neon palitra shaderda `smoothstep` bilan (branch yo'q).
- Adaptiv sifat: kadr > 21 ms bo'lsa zarracha kamayadi, < 17.5 ms bo'lsa 50 000 gacha qaytadi.
- Statistika `std::atomic` orqali UI oqimiga; rejim almashinuvi `pendingMode` orqali GL oqimida.

## Barqarorlik (crash oldini olish)
- `GLSurfaceView.onResume/onPause/queueEvent` faqat `setRenderer` dan keyin (`started` flag).
- `System.loadLibrary` try/catch -> kutubxona yuklanmasa ekranda xabar, crash yo'q.
- ES 3.0 qo'llab-quvvatlanmasa renderer umuman ishga tushmaydi, xabar ko'rsatiladi.
- Shader compile/link xatosi logcatga yoziladi va HUD'da ko'rinadi, ilova yiqilmaydi.
- Kontekst yo'qolsa (ekran o'chishi) `nativeInit` eski GL obyektlarni tozalab qayta quradi.

## Halol izoh
60–120 FPS cihazning GPU/CPU quvvatiga va ekran Hziga bog'liq. Flagmanlarda 50 000 zarracha
120 Hz da real; o'rta cihazlarda adaptiv sifat sonni pasaytiradi — HUD haqiqiy raqamni ko'rsatadi.
