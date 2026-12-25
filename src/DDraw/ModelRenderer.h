#pragma once
namespace ModelRenderer
{
    void Install();
    void Shutdown();
    void GameFrame(bool active);
    void FramePresented();
    void ViewportCovered(bool covered);
    void BeginScreenshotFrame();
    bool ConsumeScreenshotFrame();
    const char* StatusText();
    void OnGameTeardown();
    bool HasParticlesHook();
    bool CopyGafHookOriginalBytes(const unsigned char*& origBytes, unsigned long& origLen);
#ifdef TADR_MODEL_TEST
    bool HookSmokeTest();
#endif
}
