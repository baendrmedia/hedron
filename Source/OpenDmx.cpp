#include "OpenDmx.h"

#include <chrono>
#include <cstring>
#include <thread>

#if JUCE_WINDOWS
 #ifndef WIN32_LEAN_AND_MEAN
  #define WIN32_LEAN_AND_MEAN
 #endif
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <mmsystem.h>
 #pragma comment (lib, "winmm.lib")
#elif JUCE_MAC
 #include <dirent.h>
 #include <fcntl.h>
 #include <termios.h>
 #include <unistd.h>
 #include <sys/ioctl.h>
 #include <sys/select.h>
 #include <IOKit/serial/ioss.h>
#endif

namespace sl
{

using Clock = std::chrono::steady_clock;

namespace usbpro
{
std::vector<uint8_t> message (uint8_t label, const uint8_t* data, int size)
{
    std::vector<uint8_t> m;
    m.reserve ((size_t) size + 5);
    m.push_back (kStart);
    m.push_back (label);
    m.push_back ((uint8_t) (size & 0xff));
    m.push_back ((uint8_t) ((size >> 8) & 0xff));
    if (size > 0) m.insert (m.end(), data, data + size);
    m.push_back (kEnd);
    return m;
}

std::vector<uint8_t> dmxMessage (const uint8_t* channels512)
{
    uint8_t data[kUniverse + 1];
    data[0] = 0;   // start code
    std::memcpy (data + 1, channels512, (size_t) kUniverse);
    return message (kSendDmx, data, kUniverse + 1);
}

bool findReply (const std::vector<uint8_t>& r, uint8_t label, std::vector<uint8_t>& data)
{
    for (size_t i = 0; i + 4 < r.size(); ++i)
    {
        if (r[i] != kStart || r[i + 1] != label) continue;
        const size_t size = (size_t) r[i + 2] | ((size_t) r[i + 3] << 8);
        if (i + 4 + size < r.size() && r[i + 4 + size] == kEnd)
        {
            data.assign (r.begin() + (long) (i + 4), r.begin() + (long) (i + 4 + size));
            return true;
        }
    }
    return false;
}
} // namespace usbpro

// A DMX frame of 513 slots at 250 kbaud, 11 bits per slot, is 22.6 ms on the wire.
static constexpr auto kFrameWireTime = std::chrono::microseconds (22600 + 600);

static void preciseWaitUntil (Clock::time_point t)
{
    for (;;)
    {
        auto now = Clock::now();
        if (now >= t) return;
        auto left = t - now;
        if (left > std::chrono::milliseconds (2))
            std::this_thread::sleep_for (left - std::chrono::milliseconds (1));
        else
            std::this_thread::yield();
    }
}

static void busyWait (std::chrono::microseconds d)
{
    auto end = Clock::now() + d;
    while (Clock::now() < end) {}
}

//==============================================================================
#if JUCE_WINDOWS

using FT_HANDLE = void*;
using FT_STATUS = ULONG;
static constexpr FT_STATUS FT_OK = 0;

struct D2xx
{
    using PCreateList = FT_STATUS (WINAPI*) (LPDWORD);
    using PGetDetail  = FT_STATUS (WINAPI*) (DWORD, LPDWORD, LPDWORD, LPDWORD, LPDWORD, LPVOID, LPVOID, FT_HANDLE*);
    using POpen       = FT_STATUS (WINAPI*) (int, FT_HANDLE*);
    using PHandleOnly = FT_STATUS (WINAPI*) (FT_HANDLE);
    using PSetBaud    = FT_STATUS (WINAPI*) (FT_HANDLE, ULONG);
    using PSetData    = FT_STATUS (WINAPI*) (FT_HANDLE, UCHAR, UCHAR, UCHAR);
    using PSetFlow    = FT_STATUS (WINAPI*) (FT_HANDLE, USHORT, UCHAR, UCHAR);
    using PPurge      = FT_STATUS (WINAPI*) (FT_HANDLE, ULONG);
    using PWrite      = FT_STATUS (WINAPI*) (FT_HANDLE, LPVOID, DWORD, LPDWORD);
    using PLatency    = FT_STATUS (WINAPI*) (FT_HANDLE, UCHAR);
    using PTimeouts   = FT_STATUS (WINAPI*) (FT_HANDLE, ULONG, ULONG);
    using PRead       = FT_STATUS (WINAPI*) (FT_HANDLE, LPVOID, DWORD, LPDWORD);
    using PQueue      = FT_STATUS (WINAPI*) (FT_HANDLE, LPDWORD);

    HMODULE lib = nullptr;
    PCreateList createList = nullptr;
    PGetDetail getDetail = nullptr;
    POpen open = nullptr;
    PHandleOnly close = nullptr, reset = nullptr, clrRts = nullptr, breakOn = nullptr, breakOff = nullptr;
    PSetBaud setBaud = nullptr;
    PSetData setData = nullptr;
    PSetFlow setFlow = nullptr;
    PPurge purge = nullptr;
    PWrite write = nullptr;
    PLatency latency = nullptr;
    PTimeouts timeouts = nullptr;
    PRead read = nullptr;
    PQueue queue = nullptr;

    static D2xx& get()
    {
        static D2xx d;
        return d;
    }

    bool ok() const { return lib != nullptr && open != nullptr && write != nullptr; }

private:
    D2xx()
    {
        lib = LoadLibraryA ("ftd2xx.dll");
        if (lib == nullptr) lib = LoadLibraryA ("ftd2xx64.dll");
        if (lib == nullptr) return;

        auto load = [this] (auto& fn, const char* name) { fn = reinterpret_cast<std::remove_reference_t<decltype (fn)>> ((void*) GetProcAddress (lib, name)); };
        load (createList, "FT_CreateDeviceInfoList");
        load (getDetail,  "FT_GetDeviceInfoDetail");
        load (open,       "FT_Open");
        load (close,      "FT_Close");
        load (reset,      "FT_ResetDevice");
        load (clrRts,     "FT_ClrRts");
        load (breakOn,    "FT_SetBreakOn");
        load (breakOff,   "FT_SetBreakOff");
        load (setBaud,    "FT_SetBaudRate");
        load (setData,    "FT_SetDataCharacteristics");
        load (setFlow,    "FT_SetFlowControl");
        load (purge,      "FT_Purge");
        load (write,      "FT_Write");
        load (latency,    "FT_SetLatencyTimer");
        load (timeouts,   "FT_SetTimeouts");
        load (read,       "FT_Read");
        load (queue,      "FT_GetQueueStatus");

        if (! (createList && getDetail && open && close && breakOn && breakOff && setBaud && setData && write))
            lib = nullptr;
    }
};

struct OpenDmxPort::Impl
{
    FT_HANDLE handle = nullptr;
    bool timerPeriodSet = false;
    Clock::time_point lastWrite {};

    ~Impl() { close(); }

    void close()
    {
        if (handle != nullptr)
        {
            D2xx::get().close (handle);
            handle = nullptr;
        }
        if (timerPeriodSet) { timeEndPeriod (1); timerPeriodSet = false; }
    }
};

static juce::StringArray listD2xx (std::vector<int>* indices = nullptr)
{
    juce::StringArray names;
    auto& d = D2xx::get();
    if (! d.ok()) return names;

    DWORD num = 0;
    if (d.createList (&num) != FT_OK) return names;

    for (DWORD i = 0; i < num; ++i)
    {
        DWORD flags = 0, type = 0, id = 0, loc = 0;
        char serial[16] = {}, desc[64] = {};
        FT_HANDLE h = nullptr;
        if (d.getDetail (i, &flags, &type, &id, &loc, serial, desc, &h) != FT_OK) continue;
        juce::String name (desc);
        if (serial[0] != 0) name << " (" << serial << ")";
        if (name.isEmpty()) name = "FTDI device " + juce::String ((int) i + 1);
        names.add (name);
        if (indices) indices->push_back ((int) i);
    }
    return names;
}

juce::StringArray OpenDmxPort::listDevices() { return listD2xx(); }

bool OpenDmxPort::openPort (const juce::String& deviceName, juce::String& error)
{
    auto& d = D2xx::get();
    if (! d.ok())
    {
        error = "FTDI D2XX driver (ftd2xx.dll) not found. Install the FTDI driver from ftdichip.com.";
        return false;
    }

    std::vector<int> indices;
    auto names = listD2xx (&indices);
    int pick = names.indexOf (deviceName);
    if (pick < 0 && deviceName.isEmpty() && ! names.isEmpty()) pick = 0;
    if (pick < 0) { error = names.isEmpty() ? "No FTDI / Open DMX interface found." : "\"" + deviceName + "\" isn't connected."; return false; }

    FT_HANDLE h = nullptr;
    if (d.open (indices[(size_t) pick], &h) != FT_OK || h == nullptr)
    {
        error = "Couldn't open the interface. Is another program (or another Hedron) using it?";
        return false;
    }

    if (d.reset) d.reset (h);
    d.setBaud (h, pro ? 57600 : 250000);   // (the Pro is USB through and through: its rate doesn't matter)
    d.setData (h, 8, pro ? 0 : 2, 0);      // 8 bits, 2 stop bits (the Pro: 1), no parity
    if (d.setFlow) d.setFlow (h, 0, 0, 0);
    if (d.clrRts) d.clrRts (h);
    if (d.purge) d.purge (h, 1 | 2);
    if (d.latency) d.latency (h, 2);
    if (d.timeouts) d.timeouts (h, 50, 100);

    impl->handle = h;
    impl->timerPeriodSet = timeBeginPeriod (1) == TIMERR_NOERROR;
    impl->lastWrite = Clock::now() - std::chrono::seconds (1);
    return true;
}

void OpenDmxPort::close()       { impl->close(); }
bool OpenDmxPort::isOpen() const { return impl->handle != nullptr; }

bool OpenDmxPort::writeAll (const uint8_t* data, int size)
{
    DWORD written = 0;
    return impl->handle != nullptr && D2xx::get().write (impl->handle, (LPVOID) data, (DWORD) size, &written) == FT_OK && (int) written == size;
}

int OpenDmxPort::readSome (uint8_t* data, int size, int timeoutMs)
{
    auto& d = D2xx::get();
    if (impl->handle == nullptr || d.read == nullptr || d.queue == nullptr) return 0;
    const auto end = Clock::now() + std::chrono::milliseconds (timeoutMs);
    int got = 0;
    while (got < size && Clock::now() < end)
    {
        DWORD waiting = 0;
        if (d.queue (impl->handle, &waiting) != FT_OK) break;
        if (waiting == 0) { std::this_thread::sleep_for (std::chrono::milliseconds (2)); continue; }
        DWORD n = 0;
        if (d.read (impl->handle, data + got, juce::jmin ((DWORD) (size - got), waiting), &n) != FT_OK) break;
        got += (int) n;
        if (got > 4 && data[got - 1] == usbpro::kEnd) break;   // (a whole reply is there)
    }
    return got;
}

bool OpenDmxPort::sendFrame (const DmxFrame& frame, juce::String& error)
{
    if (impl->handle == nullptr) { error = "Not open."; return false; }
    auto& d = D2xx::get();
    if (pro)
    {
        const auto m = usbpro::dmxMessage (frame.data());
        if (! writeAll (m.data(), (int) m.size())) { error = "Interface disconnected."; return false; }
        return true;
    }

    // Don't break into the previous frame while the FTDI chip is still shifting it out.
    preciseWaitUntil (impl->lastWrite + kFrameWireTime);

    uint8_t buf[kUniverse + 1];
    buf[0] = 0; // start code
    std::memcpy (buf + 1, frame.data(), kUniverse);

    if (d.breakOn (impl->handle) != FT_OK) { error = "Interface disconnected."; return false; }
    busyWait (std::chrono::microseconds (150));
    d.breakOff (impl->handle);
    busyWait (std::chrono::microseconds (16));

    DWORD written = 0;
    impl->lastWrite = Clock::now();
    if (d.write (impl->handle, buf, (DWORD) sizeof (buf), &written) != FT_OK || written != sizeof (buf))
    {
        error = "Interface disconnected.";
        return false;
    }
    return true;
}

//==============================================================================
#elif JUCE_MAC

struct OpenDmxPort::Impl
{
    int fd = -1;
    Clock::time_point lastWrite {};

    ~Impl() { close(); }
    void close() { if (fd >= 0) { ::close (fd); fd = -1; } }
};

juce::StringArray OpenDmxPort::listDevices()
{
    juce::StringArray names;
    if (auto* dir = opendir ("/dev"))
    {
        while (auto* e = readdir (dir))
        {
            juce::String n (e->d_name);
            if (n.startsWith ("cu.usbserial"))
                names.add ("/dev/" + n);
        }
        closedir (dir);
    }
    names.sort (true);
    return names;
}

bool OpenDmxPort::openPort (const juce::String& deviceName, juce::String& error)
{
    auto devices = listDevices();
    auto path = deviceName;
    if (path.isEmpty() && ! devices.isEmpty()) path = devices[0];
    if (path.isEmpty() || ! devices.contains (path))
    {
        error = devices.isEmpty() ? "No FTDI / Open DMX interface found (no /dev/cu.usbserial-*)." : "\"" + path + "\" isn't connected.";
        return false;
    }

    int fd = ::open (path.toRawUTF8(), O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0) { error = "Couldn't open " + path + ". Is another program using it?"; return false; }

    fcntl (fd, F_SETFL, 0); // back to blocking writes

    termios t {};
    tcgetattr (fd, &t);
    cfmakeraw (&t);
    t.c_cflag |= (CLOCAL | CREAD | CS8);
    if (! pro) t.c_cflag |= CSTOPB;
    t.c_cflag &= ~(PARENB | CRTSCTS);
    cfsetspeed (&t, pro ? B57600 : B9600);
    if (tcsetattr (fd, TCSANOW, &t) != 0) { ::close (fd); error = "Couldn't configure " + path + "."; return false; }
    if (pro)
    {
        // the Pro makes the DMX itself: its messages go at any rate
        impl->fd = fd;
        impl->lastWrite = Clock::now() - std::chrono::seconds (1);
        return true;
    }

    speed_t speed = 250000;
    if (ioctl (fd, IOSSIOSPEED, &speed) != 0) { ::close (fd); error = "This interface doesn't accept the DMX baud rate."; return false; }

    impl->fd = fd;
    impl->lastWrite = Clock::now() - std::chrono::seconds (1);
    return true;
}

void OpenDmxPort::close()        { impl->close(); }
bool OpenDmxPort::isOpen() const { return impl->fd >= 0; }

bool OpenDmxPort::writeAll (const uint8_t* data, int size)
{
    int done = 0;
    while (impl->fd >= 0 && done < size)
    {
        const auto n = ::write (impl->fd, data + done, (size_t) (size - done));
        if (n <= 0) return false;
        done += (int) n;
    }
    return done == size;
}

int OpenDmxPort::readSome (uint8_t* data, int size, int timeoutMs)
{
    if (impl->fd < 0) return 0;
    const auto end = Clock::now() + std::chrono::milliseconds (timeoutMs);
    int got = 0;
    while (got < size)
    {
        const auto left = std::chrono::duration_cast<std::chrono::milliseconds> (end - Clock::now()).count();
        if (left <= 0) break;
        fd_set set;
        FD_ZERO (&set);
        FD_SET (impl->fd, &set);
        timeval tv { (time_t) (left / 1000), (suseconds_t) ((left % 1000) * 1000) };
        if (select (impl->fd + 1, &set, nullptr, nullptr, &tv) <= 0) break;
        const auto n = ::read (impl->fd, data + got, (size_t) (size - got));
        if (n <= 0) break;
        got += (int) n;
        if (got > 4 && data[got - 1] == usbpro::kEnd) break;   // (a whole reply is there)
    }
    return got;
}

bool OpenDmxPort::sendFrame (const DmxFrame& frame, juce::String& error)
{
    if (impl->fd < 0) { error = "Not open."; return false; }
    if (pro)
    {
        const auto m = usbpro::dmxMessage (frame.data());
        if (! writeAll (m.data(), (int) m.size())) { error = "Interface disconnected."; return false; }
        return true;
    }

    tcdrain (impl->fd);
    preciseWaitUntil (impl->lastWrite + kFrameWireTime);

    uint8_t buf[kUniverse + 1];
    buf[0] = 0;
    std::memcpy (buf + 1, frame.data(), kUniverse);

    if (ioctl (impl->fd, TIOCSBRK) != 0) { error = "Interface disconnected."; return false; }
    busyWait (std::chrono::microseconds (150));
    ioctl (impl->fd, TIOCCBRK);
    busyWait (std::chrono::microseconds (16));

    impl->lastWrite = Clock::now();
    if (::write (impl->fd, buf, sizeof (buf)) != (ssize_t) sizeof (buf))
    {
        error = "Interface disconnected.";
        return false;
    }
    return true;
}

//==============================================================================
#else

struct OpenDmxPort::Impl { void close() {} };
juce::StringArray OpenDmxPort::listDevices() { return {}; }
bool OpenDmxPort::openPort (const juce::String&, juce::String& error) { error = "Open DMX isn't supported on this platform yet."; return false; }
bool OpenDmxPort::writeAll (const uint8_t*, int) { return false; }
int OpenDmxPort::readSome (uint8_t*, int, int) { return 0; }
void OpenDmxPort::close() {}
bool OpenDmxPort::isOpen() const { return false; }
bool OpenDmxPort::sendFrame (const DmxFrame&, juce::String& error) { error = "Unsupported."; return false; }

#endif

bool OpenDmxPort::open (const juce::String& deviceName, juce::String& error, bool asPro)
{
    close();
    pro = asPro;
    firmware.clear();
    if (! openPort (deviceName, error)) return false;
    if (pro)
    {
        // ask it what it is: a Pro answers with its firmware (a plain Open DMX cable says nothing)
        const uint8_t none[2] = { 0, 0 };   // (no user settings wanted back)
        const auto ask = usbpro::message (usbpro::kGetParameters, none, 2);
        std::vector<uint8_t> back (64);
        std::vector<uint8_t> data;
        if (writeAll (ask.data(), (int) ask.size()))
        {
            back.resize ((size_t) readSome (back.data(), (int) back.size(), 400));
            if (usbpro::findReply (back, usbpro::kGetParameters, data) && data.size() >= 2)
                firmware = juce::String (data[1]) + "." + juce::String (data[0]).paddedLeft ('0', 2);
        }
    }
    return true;
}

OpenDmxPort::OpenDmxPort() : impl (std::make_unique<Impl>()) {}
OpenDmxPort::~OpenDmxPort() { close(); }

} // namespace sl
