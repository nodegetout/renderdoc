#include "renderdoc_replay.h"

#include <cmath>
#include <cstdio>
#include <cstring>

REPLAY_PROGRAM_MARKER()

static const ActionDescription *FindDraw(const rdcarray<ActionDescription> &actions)
{
  for(const ActionDescription &action : actions)
  {
    if((action.flags & ActionFlags::Drawcall) != ActionFlags::NoFlags)
      return &action;
    if(const ActionDescription *child = FindDraw(action.children))
      return child;
  }
  return nullptr;
}

static bool CheckTriangle(IReplayController &replay)
{
  const ActionDescription *draw = FindDraw(replay.GetRootActions());
  if(!draw || draw->numIndices != 3 || draw->numInstances != 1 || draw->outputs[0] == ResourceId())
  {
    std::fprintf(stderr, "Expected a three-vertex Vulkan draw with a color attachment\n");
    return false;
  }

  replay.SetFrameEvent(draw->eventId, true);
  constexpr uint32_t dimension = 64;
  const ResourceId target = draw->outputs[0];
  const bytebuf pixels = replay.GetTextureData(target, Subresource());
  if(pixels.size() != dimension * dimension * 4)
  {
    std::fprintf(stderr, "Unexpected readback size of %zu bytes\n", size_t(pixels.size()));
    return false;
  }

  const struct
  {
    uint32_t x, y;
    byte rgba[4];
  } samples[] = {
      {32, 32, {0, 255, 0, 255}},
      {14, 14, {0, 255, 0, 255}},
      {2, 2, {0, 0, 255, 255}},
      {48, 48, {0, 0, 255, 255}},
  };

  for(const auto &sample : samples)
  {
    const byte *actual = pixels.data() + 4 * (sample.y * dimension + sample.x);
    if(std::memcmp(actual, sample.rgba, sizeof(sample.rgba)))
    {
      std::fprintf(stderr, "Readback (%u, %u) was RGBA [%u, %u, %u, %u]\n",
                   sample.x, sample.y, actual[0], actual[1], actual[2], actual[3]);
      return false;
    }

    const PixelValue picked =
        replay.PickPixel(target, sample.x, sample.y, Subresource(), CompType::Typeless);
    for(size_t c = 0; c < 4; ++c)
    {
      if(!(std::abs(picked.floatValue[c] - sample.rgba[c] / 255.0f) < 1.0f / 255.0f))
      {
        std::fprintf(stderr, "Picked channel %zu at (%u, %u) was %g\n", c, sample.x,
                     sample.y, double(picked.floatValue[c]));
        return false;
      }
    }
  }

  std::printf("Vulkan draw event %u matched all four RGBA8 samples in readback and PickPixel\n",
              draw->eventId);
  return true;
}

int main(int argc, char **argv)
{
  if(argc != 2)
  {
    std::fprintf(stderr, "Usage: %s <capture.rdc>\n", argv[0]);
    return 1;
  }

  RENDERDOC_InitialiseReplay(GlobalEnvironment(), {});
  ICaptureFile *capture = RENDERDOC_OpenCaptureFile();
  ResultDetails result = capture->OpenFile(argv[1], "rdc", nullptr);
  IReplayController *replay = nullptr;
  if(result.OK())
    rdctie(result, replay) = capture->OpenCapture(ReplayOptions(), nullptr);
  capture->Shutdown();

  bool passed = false;
  if(result.OK())
  {
    passed = CheckTriangle(*replay);
    replay->Shutdown();
  }
  else
  {
    std::fprintf(stderr, "Replay failed (%u): %s\n", unsigned(result.code),
                 result.internal_msg ? result.internal_msg->c_str() : "");
  }

  RENDERDOC_ShutdownReplay();
  return passed ? 0 : 1;
}
