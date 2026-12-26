/*
 * Tests of the platform layer's parts that need no window or device: the
 * ROM's byte orders, check and kept copy, the controllers' scripts and
 * recordings, the save memory's file, and the presenter's fit and pixels.
 */

#include <SDL3/SDL.h>
#include <ultra64.h>

#include "input.h"
#include "port/nusys_host.h"
#include "presenter.h"
#include "rom_image.h"
#include "save_memory.h"
#include "test_support.h"
#include "window_place.h"

#define SUPPORTED_ROM_SIZE 0x2000000u

// --- The ROM ---

// The first two words of an image in the N64's order
static const uint8_t f_BigEndianStart[] = {0x80, 0x37, 0x12, 0x40, 0x01, 0x02, 0x03, 0x04};

static void TestRomByteOrders(void) {
    static const uint8_t halfwordSwapped[] = {0x37, 0x80, 0x40, 0x12, 0x02, 0x01, 0x04, 0x03};
    static const uint8_t little[] = {0x40, 0x12, 0x37, 0x80, 0x04, 0x03, 0x02, 0x01};
    static const uint8_t unknown[] = {0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
    uint8_t image[8];

    EXPECT(DetectRomByteOrder(f_BigEndianStart, sizeof(f_BigEndianStart)) == ROM_ORDER_BIG);
    EXPECT(
        DetectRomByteOrder(halfwordSwapped, sizeof(halfwordSwapped)) == ROM_ORDER_HALFWORD_SWAPPED
    );
    EXPECT(DetectRomByteOrder(little, sizeof(little)) == ROM_ORDER_LITTLE);
    EXPECT(DetectRomByteOrder(unknown, sizeof(unknown)) == ROM_ORDER_UNKNOWN);
    EXPECT(DetectRomByteOrder(f_BigEndianStart, 3) == ROM_ORDER_UNKNOWN);

    SDL_memcpy(image, halfwordSwapped, sizeof(image));
    EXPECT(ConvertRomToBigEndian(image, sizeof(image)));
    EXPECT(SDL_memcmp(image, f_BigEndianStart, sizeof(image)) == 0);
    SDL_memcpy(image, little, sizeof(image));
    EXPECT(ConvertRomToBigEndian(image, sizeof(image)));
    EXPECT(SDL_memcmp(image, f_BigEndianStart, sizeof(image)) == 0);
    SDL_memcpy(image, unknown, sizeof(image));
    EXPECT(!ConvertRomToBigEndian(image, sizeof(image)));
    // An image of part words is no dump
    SDL_memcpy(image, little, sizeof(image));
    EXPECT(!ConvertRomToBigEndian(image, 6));
}

// Only an image of the US release's size and code is supported
static void TestSupportedRom(void) {
    uint8_t *rom = SDL_calloc(SUPPORTED_ROM_SIZE, 1);

    SDL_memcpy(rom, f_BigEndianStart, sizeof(f_BigEndianStart));
    SDL_memcpy(rom + 0x3B, "NMFE", 4);
    EXPECT(IsSupportedRom(rom, SUPPORTED_ROM_SIZE));
    EXPECT(!IsSupportedRom(rom, SUPPORTED_ROM_SIZE / 2));
    SDL_memcpy(rom + 0x3B, "NMFJ", 4);
    EXPECT(!IsSupportedRom(rom, SUPPORTED_ROM_SIZE));
    EXPECT(!IsSupportedRom(NULL, SUPPORTED_ROM_SIZE));
    SDL_free(rom);
}

// zlib's CRC-32, whose check value is that of the digits 1 to 9
static void TestRomChecksum(void) {
    EXPECT(ComputeRomChecksum((const uint8_t *)"123456789", 9) == 0xCBF43926u);
    EXPECT(ComputeRomChecksum(f_BigEndianStart, 0) == 0);
}

// Writes size bytes to path, failing the test when it can't
static void WriteTestFile(const char *path, const void *data, size_t size) {
    EXPECT(SDL_SaveFile(path, data, size));
}

// Whether loading path fails, and SDL's error then names the problem and
// the image, by its path or by the name given, which starts it. The error
// left is the one for the name.
static bool IsRomRejected(const char *path, const char *problem) {
    static const char name[] = "That file";
    size_t size = 1;
    uint8_t *rom = LoadRomImage(path, &size);
    bool isRejected;

    if (rom != NULL) {
        SDL_free(rom);
        return false;
    }

    isRejected =
        SDL_strstr(SDL_GetError(), problem) != NULL && SDL_strstr(SDL_GetError(), path) != NULL;

    // Named otherwise, as a file that the player chose is
    rom = LoadNamedRomImage(path, name, &size);
    if (rom != NULL) {
        SDL_free(rom);
        return false;
    }

    return isRejected &&
        SDL_strstr(SDL_GetError(), problem) != NULL &&
        SDL_strncmp(SDL_GetError(), name, sizeof(name) - 1) == 0;
}

// Whether the image named otherwise was rejected for what it holds, which
// the port says in its own words, without the path
static bool IsPathHidden(const char *path) {
    return SDL_strstr(SDL_GetError(), path) == NULL;
}

// Writes an image in the N64's order to path in the .v64 order, each
// 16-bit pair swapped
static void WriteSwappedRom(const char *path, const uint8_t *rom, size_t size) {
    uint8_t *swapped = SDL_malloc(size);
    size_t i;

    SDL_assert(swapped != NULL && size % 2 == 0);
    for (i = 0; i < size; i += 2) {
        swapped[i] = rom[i + 1];
        swapped[i + 1] = rom[i];
    }

    WriteTestFile(path, swapped, size);
    SDL_free(swapped);
}

// Each image that isn't the unmodified US release is refused, saying why
static void TestRomRejections(void) {
    const char *path = "platform_test_rom.v64";
    uint8_t *rom = SDL_calloc(SUPPORTED_ROM_SIZE, 1);
    char expected[32];

    (void)SDL_RemovePath(path);
    EXPECT(IsRomRejected(path, "can't be read"));

    WriteTestFile(path, f_BigEndianStart, sizeof(f_BigEndianStart));
    EXPECT(IsRomRejected(path, "isn't an N64 ROM image"));
    EXPECT(IsPathHidden(path));

    SDL_memcpy(rom, f_BigEndianStart, sizeof(f_BigEndianStart));
    SDL_memcpy(rom + 0x3B, "NMFJ", 4);
    WriteSwappedRom(path, rom, SUPPORTED_ROM_SIZE);
    EXPECT(IsRomRejected(path, "game code NMFE"));
    EXPECT(IsPathHidden(path));

    // The US release's header on other contents. The message gives the
    // image's checksum in the N64's order, so the dump was converted.
    SDL_memcpy(rom + 0x3B, "NMFE", 4);
    WriteSwappedRom(path, rom, SUPPORTED_ROM_SIZE);
    SDL_snprintf(
        expected,
        sizeof(expected),
        "CRC-32 is %08" SDL_PRIX32 ",",
        ComputeRomChecksum(rom, SUPPORTED_ROM_SIZE)
    );
    EXPECT(IsRomRejected(path, expected));
    EXPECT(IsRomRejected(path, "2FC4C216"));
    EXPECT(IsPathHidden(path));

    (void)SDL_RemovePath(path);
    SDL_free(rom);
}

// Whether the file at path holds exactly size bytes of data
static bool HoldsBytes(const char *path, const void *data, size_t size) {
    size_t heldSize = 0;
    void *held = SDL_LoadFile(path, &heldSize);
    bool isSame = held != NULL && heldSize == size && SDL_memcmp(held, data, size) == 0;

    SDL_free(held);
    return isSame;
}

// The first place that holds a file is the ROM's, whatever the file holds,
// past the places that are none, hold nothing or hold a folder
static void TestFindsRomPlace(void) {
    static const char absent[] = "platform_test_absent.z64";
    static const char folder[] = "platform_test_folder_rom.z64";
    static const char first[] = "platform_test_first.z64";
    static const char second[] = "platform_test_second.z64";
    const char *places[5];

    (void)SDL_RemovePath(absent);
    EXPECT(SDL_CreateDirectory(folder));
    WriteTestFile(first, "x", 1);
    WriteTestFile(second, "y", 1);
    places[0] = NULL;
    places[1] = absent;
    places[2] = folder;
    places[3] = first;
    places[4] = second;
    EXPECT(FindRomPlace(places, 5) == 3);
    EXPECT(FindRomPlace(places + 4, 1) == 0);
    EXPECT(FindRomPlace(places, 3) == ROM_PLACE_NONE);
    EXPECT(FindRomPlace(places, 0) == ROM_PLACE_NONE);

    (void)SDL_RemovePath(folder);
    (void)SDL_RemovePath(first);
    (void)SDL_RemovePath(second);
}

static void ExpectProgramFolder(
    const char *base, const char *image, const char *mount, const char *expected
) {
    char *folder = FindProgramFolder(base, image, mount);

    EXPECT(folder != NULL);
    if (folder != NULL) {
        EXPECT_STRING(folder, expected);
    }

    SDL_free(folder);
}

// The ROM is looked for beside the file that the player started, which an
// AppImage's own folder isn't
static void TestFindsProgramFolder(void) {
    const char *const mount = "/tmp/.mount_mario";
    const char *const inside = "/tmp/.mount_mario/usr/bin/";

    ExpectProgramFolder("/opt/golf/", NULL, NULL, "/opt/golf/");
    ExpectProgramFolder(inside, "/home/a/Golf.AppImage", mount, "/home/a/");
    ExpectProgramFolder(inside, "/Golf.AppImage", mount, "/");
    ExpectProgramFolder(inside, "/home/a/Golf.AppImage", "/tmp/.mount_mario/", "/home/a/");
    // Started by another AppImage, whose variables it inherits
    ExpectProgramFolder("/opt/golf/", "/home/a/Terminal.AppImage", mount, "/opt/golf/");
    ExpectProgramFolder(
        "/tmp/.mount_mario2/", "/home/a/Terminal.AppImage", mount, "/tmp/.mount_mario2/"
    );
    // Variables that say nothing
    ExpectProgramFolder(inside, NULL, mount, inside);
    ExpectProgramFolder(inside, "/home/a/Golf.AppImage", NULL, inside);
    ExpectProgramFolder(inside, "/home/a/Golf.AppImage", "", inside);
    ExpectProgramFolder(inside, "Golf.AppImage", mount, inside);
    EXPECT(FindProgramFolder(NULL, "/home/a/Golf.AppImage", mount) == NULL);
}

// A copy of the player's ROM is written whole, over any copy before it,
// and leaves nothing behind where it can't be written
static void TestStoresRomImage(void) {
    static const char path[] = "platform_test_stored.z64";
    static const char temporary[] = "platform_test_stored.z64.new";
    static const char unwritable[] = "platform_test_no_such_folder/stored.z64";
    static const char folder[] = "platform_test_folder.z64";
    static const char folderTemporary[] = "platform_test_folder.z64.new";
    static const uint8_t longer[] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};

    (void)SDL_RemovePath(path);
    // What a store cut off by a crash left
    EXPECT(SDL_SaveFile(temporary, "stale", 5));
    EXPECT(StoreRomImage(path, longer, sizeof(longer)));
    EXPECT(HoldsBytes(path, longer, sizeof(longer)));
    EXPECT(!SDL_GetPathInfo(temporary, NULL));

    // A shorter copy leaves none of the longer one's end
    EXPECT(StoreRomImage(path, f_BigEndianStart, sizeof(f_BigEndianStart)));
    EXPECT(HoldsBytes(path, f_BigEndianStart, sizeof(f_BigEndianStart)));
    EXPECT(!SDL_GetPathInfo(temporary, NULL));

    // Nowhere to write
    SDL_ClearError();
    EXPECT(!StoreRomImage(unwritable, longer, sizeof(longer)));
    EXPECT(SDL_strstr(SDL_GetError(), unwritable) != NULL);

    // Written beside, but not renamed into place, over a folder
    (void)SDL_RemovePath(folderTemporary);
    EXPECT(SDL_CreateDirectory(folder));
    SDL_ClearError();
    EXPECT(!StoreRomImage(folder, longer, sizeof(longer)));
    EXPECT(SDL_strstr(SDL_GetError(), folder) != NULL);
    EXPECT(!SDL_GetPathInfo(folderTemporary, NULL));

    (void)SDL_RemovePath(folder);
    (void)SDL_RemovePath(path);
}

// Reads the first port's buttons as the game does once a frame
static u16 ReadFirstPortButtons(void) {
    OSContPad pad;

    PcReadControllerPad(0, &pad);
    return pad.button;
}

// The game's nth read of the first port gets the script's pad at frame n,
// and counts n + 1 frames. Reads of the other ports count no frames, and a
// script played afresh counts from frame 0 again.
static void TestScriptedFrames(void) {
    char error[64];
    InputScript *script = ParseInputScript("2 A\n3\n", error, sizeof(error));
    OSContPad pad;

    EXPECT(script != NULL);
    // Without SDL's gamepads, no device joins the ports
    InitControllers();
    PlayInputScript(script);
    EXPECT(ReadFirstPortButtons() == 0);
    PcReadControllerPad(1, &pad);
    EXPECT(ReadFirstPortButtons() == 0);
    EXPECT(ReadFirstPortButtons() == A_BUTTON);
    EXPECT(ReadFirstPortButtons() == 0);
    EXPECT(CountGameFrames() == 4);

    PlayInputScript(script);
    EXPECT(CountGameFrames() == 0);
    EXPECT(ReadFirstPortButtons() == 0);
    EXPECT(ReadFirstPortButtons() == 0);
    EXPECT(ReadFirstPortButtons() == A_BUTTON);
    PlayInputScript(NULL);
    ShutdownControllers();
    FreeInputScript(script);
}

// What the game reads from the first port, scripted or not, is recorded
// by the same frames
static void TestRecordsReadFrames(void) {
    char error[64];
    char text[256] = {0};
    InputScript *script = ParseInputScript("1 B\n", error, sizeof(error));
    InputRecorder *recorder = CreateInputRecorder(SDL_IOFromMem(text, sizeof(text) - 1), "");
    OSContPad pad;

    EXPECT(script != NULL && recorder != NULL);
    InitControllers();
    PlayInputScript(script);
    RecordFirstPort(recorder);
    (void)ReadFirstPortButtons();
    PcReadControllerPad(2, &pad);
    (void)ReadFirstPortButtons();
    (void)ReadFirstPortButtons();
    RecordFirstPort(NULL);
    (void)ReadFirstPortButtons();
    EXPECT(CloseInputRecorder(recorder));
    EXPECT(SDL_strcmp(text, "0\n1 B\n# Ends at frame 3\n") == 0);
    PlayInputScript(NULL);
    ShutdownControllers();
    FreeInputScript(script);
}

// --- The save memory ---

// The file goes in the test's working directory
static void TestSaveMemory(void) {
    const char *path = "platform_test_save.sra";
    u8 stored[PC_SRAM_SIZE];
    u8 loaded[PC_SRAM_SIZE];
    u8 *longer;
    uint32_t crc;
    int i;

    (void)SDL_RemovePath(path);
    for (i = 0; i < PC_SRAM_SIZE; i++) {
        stored[i] = (u8)(i * 7);
    }

    // With no file yet, the memory is left as it was, and has no checksum
    SetSaveMemoryPath(path);
    EXPECT(!ChecksumSaveMemory(PC_SRAM_SIZE, &crc));
    SDL_memset(loaded, 0xAA, sizeof(loaded));
    PcLoadSaveMemory(loaded, sizeof(loaded));
    EXPECT(loaded[0] == 0xAA && loaded[PC_SRAM_SIZE - 1] == 0xAA);

    PcStoreSaveMemory(stored, sizeof(stored));
    PcLoadSaveMemory(loaded, sizeof(loaded));
    EXPECT(SDL_memcmp(stored, loaded, sizeof(stored)) == 0);
    EXPECT(ChecksumSaveMemory(PC_SRAM_SIZE, &crc) && crc == SDL_crc32(0, stored, sizeof(stored)));

    // A file of another size isn't loaded
    SDL_memset(loaded, 0xAA, sizeof(loaded));
    PcLoadSaveMemory(loaded, sizeof(loaded) / 2);
    EXPECT(loaded[0] == 0xAA);
    EXPECT(!ChecksumSaveMemory(PC_SRAM_SIZE / 2, &crc));

    // Nor is a file a byte short of the size or a byte past it
    longer = SDL_calloc(PC_SRAM_SIZE + 1, 1);
    EXPECT(SDL_SaveFile(path, longer, PC_SRAM_SIZE - 1));
    PcLoadSaveMemory(loaded, sizeof(loaded));
    EXPECT(loaded[0] == 0xAA && loaded[PC_SRAM_SIZE - 1] == 0xAA);
    EXPECT(!ChecksumSaveMemory(PC_SRAM_SIZE, &crc));
    EXPECT(SDL_SaveFile(path, longer, PC_SRAM_SIZE + 1));
    PcLoadSaveMemory(loaded, sizeof(loaded));
    EXPECT(loaded[0] == 0xAA && loaded[PC_SRAM_SIZE - 1] == 0xAA);
    EXPECT(!ChecksumSaveMemory(PC_SRAM_SIZE, &crc));
    SDL_free(longer);

    // Without a path, nothing is kept
    SetSaveMemoryPath(NULL);
    PcLoadSaveMemory(loaded, sizeof(loaded));
    EXPECT(loaded[0] == 0xAA);
    EXPECT(!ChecksumSaveMemory(PC_SRAM_SIZE, &crc));

    (void)SDL_RemovePath(path);
}

// --- The presenter ---

static void TestFitScreen(void) {
    SDL_Rect area = FitScreenToWindow(640, 480, SCREEN_FIT_ASPECT);

    EXPECT(area.x == 0 && area.y == 0 && area.w == 640 && area.h == 480);
    // A wide window has bars at the sides
    area = FitScreenToWindow(1920, 1080, SCREEN_FIT_ASPECT);
    EXPECT(area.w == 1440 && area.h == 1080 && area.x == 240 && area.y == 0);
    // A tall one at the top and bottom
    area = FitScreenToWindow(800, 1000, SCREEN_FIT_ASPECT);
    EXPECT(area.w == 800 && area.h == 600 && area.x == 0 && area.y == 200);
}

// The largest whole multiple of the screen that fits, centered
static void TestFitScreenByWholeMultiples(void) {
    SDL_Rect area = FitScreenToWindow(1920, 1080, SCREEN_FIT_INTEGER);

    EXPECT(area.w == 1280 && area.h == 960 && area.x == 320 && area.y == 60);
    area = FitScreenToWindow(960, 720, SCREEN_FIT_INTEGER);
    EXPECT(area.w == 960 && area.h == 720 && area.x == 0 && area.y == 0);
    // A pixel short of a multiple takes the one below
    area = FitScreenToWindow(959, 720, SCREEN_FIT_INTEGER);
    EXPECT(area.w == 640 && area.h == 480 && area.x == 159 && area.y == 120);
    area = FitScreenToWindow(960, 719, SCREEN_FIT_INTEGER);
    EXPECT(area.w == 640 && area.h == 480 && area.x == 160 && area.y == 119);
    // A tall window is limited by its width
    area = FitScreenToWindow(700, 1000, SCREEN_FIT_INTEGER);
    EXPECT(area.w == 640 && area.h == 480 && area.x == 30 && area.y == 260);
    // In a window smaller than the screen, it keeps the screen's shape
    area = FitScreenToWindow(319, 240, SCREEN_FIT_INTEGER);
    EXPECT(area.w == 319 && area.h == 239 && area.x == 0 && area.y == 0);
    area = FitScreenToWindow(320, 240, SCREEN_FIT_INTEGER);
    EXPECT(area.w == 320 && area.h == 240);
}

static void TestFitScreenByStretching(void) {
    SDL_Rect area = FitScreenToWindow(1920, 1080, SCREEN_FIT_STRETCH);

    EXPECT(area.x == 0 && area.y == 0 && area.w == 1920 && area.h == 1080);
}

// The scale to draw at for a display: the least that covers its height, or
// for whole multiples, the most that fits it, so that fullscreen shows
// the drawing one for one
static void TestScreenScale(void) {
    EXPECT(ChooseScreenScale(1920, 1080, SCREEN_FIT_ASPECT) == 5);
    EXPECT(ChooseScreenScale(1920, 960, SCREEN_FIT_ASPECT) == 4);
    EXPECT(ChooseScreenScale(1920, 961, SCREEN_FIT_ASPECT) == 5);
    EXPECT(ChooseScreenScale(1920, 1080, SCREEN_FIT_STRETCH) == 5);
    EXPECT(ChooseScreenScale(1920, 1080, SCREEN_FIT_INTEGER) == 4);
    EXPECT(ChooseScreenScale(2560, 1440, SCREEN_FIT_INTEGER) == 6);
    // A tall display is limited by its width
    EXPECT(ChooseScreenScale(1279, 2400, SCREEN_FIT_INTEGER) == 3);
    // A display smaller than the screen still draws at 1
    EXPECT(ChooseScreenScale(300, 200, SCREEN_FIT_INTEGER) == 1);
    EXPECT(ChooseScreenScale(300, 200, SCREEN_FIT_ASPECT) == 1);
}

// A whole multiple of the source's pixels, one for one or more, is shown
// sharp; anything else is filtered
static void TestScreenFilter(void) {
    SDL_Rect area = {320, 60, 1280, 960};

    EXPECT(PickScreenFilter(320, 240, area) == SDL_GPU_FILTER_NEAREST);
    EXPECT(PickScreenFilter(1280, 960, area) == SDL_GPU_FILTER_NEAREST);
    EXPECT(PickScreenFilter(1920, 1440, area) == SDL_GPU_FILTER_LINEAR);
    area.w = 1440;
    area.h = 1080;
    EXPECT(PickScreenFilter(320, 240, area) == SDL_GPU_FILTER_LINEAR);
    // Both sides must be multiples
    area.w = 1280;
    EXPECT(PickScreenFilter(320, 240, area) == SDL_GPU_FILTER_LINEAR);
    area.w = 1440;
    area.h = 960;
    EXPECT(PickScreenFilter(320, 240, area) == SDL_GPU_FILTER_LINEAR);
}

static void TestScreenPixels(void) {
    static const uint16_t pixels[] = {0xFFFF, 0xF801, 0x0001, 0x07C0};
    uint32_t rgba[SDL_arraysize(pixels)];

    ExpandScreenPixels(pixels, SDL_arraysize(pixels), rgba);
    EXPECT(rgba[0] == 0xFFFFFFFFu);
    EXPECT(rgba[1] == 0xFF0000FFu);
    EXPECT(rgba[2] == 0xFF000000u);
    EXPECT(rgba[3] == 0xFF00FF00u);
}

// The game's CPU code reads the frame's memory as words too, two pixels at a
// time, as CaptureHudAnimationFrame does. The presenter reads it as the VI
// does, as bytes, whatever the CPU took them for; the type sanitizer reports
// a read as pixels of memory that the CPU last read as words.
static void TestReadsScreenWhateverTheCpuReadItAs(void) {
    static const uint16_t pixels[] = {0xF801, 0x07C0};
    uint32_t rgba[SDL_arraysize(pixels)];
    void *memory = SDL_malloc(sizeof(pixels));
    uint32_t word;

    EXPECT(memory != NULL);
    SDL_memcpy(memory, pixels, sizeof(pixels));
    // Volatile, so that the compiler can't take the word from the copy
    word = *(const volatile uint32_t *)memory;
    EXPECT(word != 0);

    ExpandScreenPixels(memory, SDL_arraysize(pixels), rgba);
    EXPECT(rgba[0] == 0xFF0000FFu);
    EXPECT(rgba[1] == 0xFF00FF00u);
    SDL_free(memory);
}

// Each wanted mode with each that the display may lack
static void TestPresentModeFallbacks(void) {
    const SDL_GPUPresentMode vsync = SDL_GPU_PRESENTMODE_VSYNC;
    const SDL_GPUPresentMode mailbox = SDL_GPU_PRESENTMODE_MAILBOX;
    const SDL_GPUPresentMode immediate = SDL_GPU_PRESENTMODE_IMMEDIATE;

    EXPECT(PickPresentMode(vsync, true, true) == vsync);
    EXPECT(PickPresentMode(mailbox, true, true) == mailbox);
    EXPECT(PickPresentMode(mailbox, false, true) == vsync);
    EXPECT(PickPresentMode(immediate, true, true) == immediate);
    EXPECT(PickPresentMode(immediate, true, false) == mailbox);
    EXPECT(PickPresentMode(immediate, false, false) == vsync);
}

// Only Metal's swapchain acquire records no commands; the others', and an
// unknown driver's, are taken to
static void TestSwapchainAcquireRecording(void) {
    EXPECT(!DoesSwapchainAcquireRecord("metal"));
    EXPECT(DoesSwapchainAcquireRecord("vulkan"));
    EXPECT(DoesSwapchainAcquireRecord("direct3d12"));
    EXPECT(DoesSwapchainAcquireRecord("metal2"));
    EXPECT(DoesSwapchainAcquireRecord(NULL));
}

// Whether a window of 800x600 at x, y shows enough of its top on the
// displays
static bool IsShown(int x, int y, const SDL_Rect *displays, int count) {
    const SDL_Rect window = {x, y, 800, 600};

    return IsWindowPlaceVisible(&window, displays, count);
}

// The window's top must overlap one display by 64x32 at least: each edge
// of a display at that overlap and one pixel less
static void TestWindowPlaces(void) {
    static const SDL_Rect displays[] = {{0, 0, 1920, 1080}, {1920, 0, 1280, 1024}};
    const SDL_Rect one = displays[0];

    EXPECT(IsShown(100, 100, &one, 1));
    EXPECT(IsShown(1920 - 64, 0, &one, 1));
    EXPECT(!IsShown(1920 - 63, 0, &one, 1));
    EXPECT(IsShown(64 - 800, 0, &one, 1));
    EXPECT(!IsShown(63 - 800, 0, &one, 1));
    EXPECT(IsShown(0, 1080 - 32, &one, 1));
    EXPECT(!IsShown(0, 1080 - 31, &one, 1));
    EXPECT(!IsShown(0, -1, &one, 1));
    EXPECT(!IsShown(0, 0, NULL, 0));

    // The second display holds the window that's off the first
    EXPECT(IsShown(1921, 990, displays, 2));
    EXPECT(!IsShown(1921, 1024 - 31, &displays[1], 1));
    EXPECT(IsShown(1921, 1024 - 32, displays, 2));

    // 40 pixels on each of two displays is on neither
    {
        const SDL_Rect straddling = {1880, 0, 80, 600};

        EXPECT(!IsWindowPlaceVisible(&straddling, displays, 2));
    }
}

int main(void) {
    TestRomByteOrders();
    TestSupportedRom();
    TestRomChecksum();
    TestRomRejections();
    TestFindsRomPlace();
    TestFindsProgramFolder();
    TestStoresRomImage();
    TestScriptedFrames();
    TestRecordsReadFrames();
    TestSaveMemory();
    TestFitScreen();
    TestFitScreenByWholeMultiples();
    TestFitScreenByStretching();
    TestScreenFilter();
    TestScreenScale();
    TestScreenPixels();
    TestReadsScreenWhateverTheCpuReadItAs();
    TestPresentModeFallbacks();
    TestSwapchainAcquireRecording();
    TestWindowPlaces();
    return ReportTestResults("platform_test");
}
