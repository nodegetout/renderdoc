#pragma once

#include "replay/dummy_driver.h"

namespace MTL
{
class Texture;
}

// Window and texture presentation shared by Metal replay outputs.
class MetalOutputDriver : public DummyDriver
{
public:
  MetalOutputDriver();
  ~MetalOutputDriver() override;

  uint64_t MakeOutputWindow(WindowingData window, bool depth) override;
  void DestroyOutputWindow(uint64_t id) override;
  bool CheckResizeOutputWindow(uint64_t id) override;
  void GetOutputWindowDimensions(uint64_t id, int32_t &w, int32_t &h) override;
  void GetOutputWindowData(uint64_t id, bytebuf &ret) override;
  void BindOutputWindow(uint64_t id, bool depth) override;
  void ClearOutputWindowColor(uint64_t id, FloatVector col) override;
  void RenderCheckerboard(FloatVector dark, FloatVector light) override;
  bool RenderTexture(TextureDisplay cfg) override;
  void FlipOutputWindow(uint64_t id) override;

protected:
  virtual MTL::Texture *GetDisplayTexture(ResourceId id) = 0;

private:
  struct Outputs;
  Outputs *m_Outputs;
};
