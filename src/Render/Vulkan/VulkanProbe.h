/************************************************************************
     File:        VulkanProbe.h

     Comment:     Step 0 of the move to Vulkan (docs/adr/0022): find
                  Vulkan on this computer and list the graphics cards it
                  offers, without opening a window.

                  OpenGL hands the program one card, picked by the
                  driver (the exports in main.cpp only ask the driver for
                  the fast one). Vulkan lists every card and lets the
                  program choose, so the choice lives here, as a plain
                  function (chooseGpu) that tests/VulkanProbeCheck.cpp
                  checks without a card.

                  "--renderer vulkan" runs this and ends; it draws once
                  step 2 opens a Vulkan window.

*************************************************************************/
#pragma once

#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

struct VkPhysicalDevice_T; // a VkPhysicalDevice, without the Vulkan headers here

namespace VulkanProbe
{
// The Vulkan version the renderer will be written against: 1.3 adds dynamic
// rendering and synchronization2 to the core, which leave out two of the
// older objects (render passes, framebuffers) and a lot of barrier detail.
const uint32_t kNeededMajor = 1;
const uint32_t kNeededMinor = 3;

enum class Kind
{
    Discrete,   // its own chip and memory (the RTX, the GTX 1650)
    Integrated, // part of the processor, sharing its memory (Radeon 860M)
    Virtual,    // a virtual machine's
    Cpu,        // drawn by the processor (lavapipe in the Linux checks)
    Other
};

struct Gpu
{
    std::string name;
    Kind kind = Kind::Other;
    uint32_t apiVersion = 0; // VK_MAKE_API_VERSION packing; see versionText()
    std::string driver;      // driver name and version, if the card says (Vulkan 1.2+)
    uint64_t memory = 0;     // bytes in its largest device-local memory heap
    bool graphics = false;   // has a queue family that can draw
};

struct Report
{
    bool loaderFound = false;     // vulkan-1.dll / libvulkan.so.1 could be loaded
    uint32_t loaderVersion = 0;   // the highest instance version the loader offers
    bool validationLayer = false; // VK_LAYER_KHRONOS_validation is installed (Vulkan SDK)
    std::vector<Gpu> gpus;
    int chosen = -1; // index into gpus, -1 if none can run the renderer
    std::string error;
};

// Is VK_LAYER_KHRONOS_validation installed (it comes with the Vulkan SDK, or
// the vulkan-validation-layers package on Linux)? volkInitialize() first.
bool hasValidationLayer();

// What Vulkan says about one card (VulkanRenderer asks too). `graphics` is
// whether a queue family can draw; showing in a window is asked separately.
Gpu describe(VkPhysicalDevice_T *device);

// Can this card run the renderer: draws, and speaks Vulkan 1.3 or later?
bool usable(const Gpu &gpu);

// The card the renderer would use: a usable discrete card first, then an
// integrated one, then any other usable one; among equals, the one with
// more memory, then the first listed. -1 if none is usable.
int chooseGpu(const std::vector<Gpu> &gpus);

// Loads Vulkan, makes an instance, asks it about every card, and lets it go.
Report probe();

const char *kindName(Kind kind);
std::string versionText(uint32_t apiVersion); // "1.3.280"

// The report as lines of text, for --renderer vulkan.
void print(const Report &report, FILE *out);
} // namespace VulkanProbe
