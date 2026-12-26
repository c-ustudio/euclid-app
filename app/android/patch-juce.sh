#!/bin/sh
# Six repairs in JUCE 8.0.4 for Android (juce/ isn't in git, so each build looks whether they're there and puts them in).
set -e
W="$(cd "$(dirname "$0")/../.." && pwd)/juce/modules/juce_gui_basics/native/juce_Windowing_android.cpp"
# 1. It aborts ("Pure virtual function called!") when a preset is picked from a sub-menu: a finger's lift closes the
#    sub-menu's window, which is then sent one more event though it's gone. JUCE's master checks for it; this puts the check in
if ! sed -n '/void handleMouseUpCallback/,/offscreenMousePos/p' "$W" | grep -qE "isValidPeer|self == nullptr"; then
  sed -i.bak '/void handleMouseUpCallback/,/offscreenMousePos/ s/index);/index); if (! isValidPeer (this)) return;   \/\/ (Euclid: the lift closed this window)/' "$W" && rm "$W.bak"
  sed -n '/void handleMouseUpCallback/,/offscreenMousePos/p' "$W" | grep -q isValidPeer || { echo "couldn't put the touch fix into JUCE: $W"; exit 1; }
fi
# 2. Its windows don't say that they draw behind the system's bars themselves, so Android puts black there while the app opens
#    (FLAG_DRAWS_SYSTEM_BAR_BACKGROUNDS, in both places where it makes a window's settings)
if ! grep -q "FLAG_LAYOUT_NO_LIMITS = 0x200 | (int) 0x80000000" "$W"; then
  sed -i.bak 's/FLAG_LAYOUT_NO_LIMITS = 0x200;/FLAG_LAYOUT_NO_LIMITS = 0x200 | (int) 0x80000000;   \/\/ (Euclid: and it draws behind the bars)/' "$W" && rm "$W.bak"
  [ "$(grep -c "FLAG_LAYOUT_NO_LIMITS = 0x200 | (int) 0x80000000" "$W")" = 1 ] || { echo "couldn't put the bars' fix into JUCE: $W"; exit 1; }
fi
# 3. A menu, a list or a box is a window beside the main one, and their order can go wrong: after an update Android has put the main window
#    over a menu that was open, so it couldn't be seen. Made as windows inside the main one (panels), Android always shows them over it
if ! grep -q "TYPE_APPLICATION_PANEL" "$W"; then
  python3 - "$W" <<'PY' || { echo "couldn't put the menus' fix into JUCE: $W"; exit 1; }
import sys
p = sys.argv[1]; s = open(p, newline='').read(); nl = '\r\n' if '\r\n' in s else '\n'; s = s.replace('\r\n', '\n')
def put(a, b):
    global s
    if s.count(a) != 1: sys.exit(f"{s.count(a)} times instead of once: {a}")
    s = s.replace(a, b)
P = 'AndroidWindowManagerLayoutParams'
put(' METHOD (create,           "<init>",             "(IIIIIII)V") \\\n', ' METHOD (create,           "<init>",             "(IIIIIII)V") \\\n FIELD  (token,            "token",              "Landroid/os/IBinder;") \\\n')
new = f'            LocalRef<jobject> windowLayoutParams (env->NewObject ({P}, {P}.create,\n' + ' ' * 66 + 'physicalBounds.getWidth()'
put(new, '            findMainWindow();\n' + new)
put('TYPE_APPLICATION, FLAG_NOT_TOUCH_MODAL | FLAG_LAYOUT_IN_SCREEN | FLAG_LAYOUT_NO_LIMITS | FLAG_NOT_FOCUSABLE,', 'windowType(), FLAG_NOT_TOUCH_MODAL | FLAG_LAYOUT_IN_SCREEN | FLAG_LAYOUT_NO_LIMITS | FLAG_NOT_FOCUSABLE,')
put('TYPE_APPLICATION, FLAG_NOT_TOUCH_MODAL | FLAG_LAYOUT_IN_SCREEN | FLAG_LAYOUT_NO_LIMITS,', 'windowType(), FLAG_NOT_TOUCH_MODAL | FLAG_LAYOUT_IN_SCREEN | FLAG_LAYOUT_NO_LIMITS,')
token = f'env->SetObjectField (windowLayoutParams.get(), {P}.token, mainWindow.get());\n'
a = f'            env->SetIntField (windowLayoutParams.get(), {P}.windowAnimations, 0x01030000 /* android.R.style.Animation */);\n'; put(a, a + ' ' * 12 + token)
a = '                env->CallVoidMethod (viewGroup.get(), AndroidViewManager.updateViewLayout'; put(a, ' ' * 16 + token + a)
put('    static constexpr int TYPE_APPLICATION = 0x2;\n', """    static constexpr int TYPE_APPLICATION = 0x2, TYPE_APPLICATION_PANEL = 1000;

    // (Euclid: a menu, a list or a box is a window inside the main one, which Android always shows over it. As windows beside each other their
    // order can go wrong: after an update Android has put the main window over a menu that was open)
    GlobalRef mainWindow;
    int windowType() const { return mainWindow != nullptr ? TYPE_APPLICATION_PANEL : TYPE_APPLICATION; }
    void findMainWindow()
    {
        auto* main = Desktop::getInstance().getKioskModeComponent();
        auto* peer = main != nullptr && main != &component ? dynamic_cast<AndroidComponentPeer*> (main->getPeer()) : nullptr;
        if (peer == nullptr || ! peer->viewGroupIsWindow) return;
        auto* env = getEnv();
        const LocalRef<jclass> c (env->GetObjectClass (peer->view.get()));
        mainWindow = GlobalRef (LocalRef<jobject> (env->CallObjectMethod (peer->view.get(), env->GetMethodID (c.get(), "getWindowToken", "()Landroid/os/IBinder;"))));
    }
""")
open(p, 'w', newline='').write(s.replace('\n', nl))
PY
fi
# 4. A damaged JPEG: the decoder says that it can't go on, JUCE only makes a note of it and goes on, and that ends the app. Now it gives its
#    memory back and stops there (App::loadUserFile catches it). Not only Android's: the desktop's checks need it too
J="$(dirname "$W")/../../juce_graphics/image_formats/juce_JPEGLoader.cpp"
if ! grep -q "jpeg_destroy (p); throw" "$J"; then
  sed -i.bak 's/\*((bool\*) (p->client_data)) = true;\( throw p->err->msg_code;\)\{0,1\}/*((bool*) (p->client_data)) = true; jpeg_destroy (p); throw p->err->msg_code;/' "$J" && rm "$J.bak"
  [ "$(grep -c "client_data)) = true; jpeg_destroy (p); throw p->err->msg_code;" "$J")" = 1 ] || { echo "couldn't put the pictures' fix into JUCE: $J"; exit 1; }
fi
# 5. A window keeps the scale it was opened with: when the display's size setting (or its resolution) changes while Euclid is open, it drew in
#    a part of the screen only. Now it takes the scale again with every change of the display
if ! grep -q "Euclid: the scale as it is now" "$W"; then
  sed -i.bak '/void handleScreenSizeChange() override/,/ComponentPeer::handleScreenSizeChange();/ s/^\( *\)ComponentPeer::handleScreenSizeChange();/\1if (auto* d = Desktop::getInstance().getDisplays().getPrimaryDisplay()) scale = (float) d->scale;   \/\/ (Euclid: the scale as it is now)\n&/' "$W" && rm "$W.bak"
  [ "$(grep -c "Euclid: the scale as it is now" "$W")" = 1 ] || { echo "couldn't put the scale's fix into JUCE: $W"; exit 1; }
fi
# 6. The sound's way out. JUCE asks Android for low latency everywhere and makes the buffer as short as its setting says. Over Bluetooth Android refuses that,
#    and then two things went wrong. Oboe turned the sound into the earbuds' own rate by itself (96000 Hz with LDAC) and counted the buffer in *those*: 1024 was
#    10.7 ms, and Android takes 21.3 at a time. It ran dry dozens of times a second, crackled and slowed down (on earbuds with LDAC). And after
#    the earbuds came back there was room for 43 ms at the very most, whatever the setting said.
#    Now: a quick stream as before, and where Android gives none, once more with real room, counted in our own rate. It still *asks* for low latency there: only
#    then does Android fetch the sound in small pieces of 20 ms. An ordinary stream is asked for half its room at a time (AudioFlinger, createTrack_l), so 120 ms
#    of it would be all but empty each time. The app says how much room and which way (juce::EuclidStream), and can ask for more while it plays (App::roomForSound).
#    Also: no streams opened only to ask how long a burst is (two at each start); a stream that's being opened again plays silence, not what was in its memory;
#    Oboe's own thread lets go of Java before it ends; a session isn't taken away while that thread is still opening it again; and the room a block is made in
#    grows with the block: another way out may fetch bigger ones than the first had room for, and JUCE wrote past the end of it.
#    And Android is told how long a piece may take (its performance hints, which Oboe has and JUCE leaves off). Without that the sound's thread, an ordinary
#    one over Bluetooth, spent 80 % of its time on a phone's small cores at 1.5 GHz: up to 14 ms of work for 20 ms of sound, and one hitch more was a dropout.
#    5 (0.18.12): the wait for Oboe's thread again after the streams are closed, and start() and that thread never at the same stream at once.
O="$(dirname "$W")/../../juce_audio_devices/native/juce_Oboe_android.cpp"
F="$(dirname "$O")/oboe/src/common/FilterAudioStream.h"
H="$(dirname "$O")/oboe/src/aaudio/AudioStreamAAudio.cpp"
if ! grep -q "Euclid: the way out, 5" "$O"; then
  if grep -q "EuclidStream" "$O"; then git -C "$(dirname "$O")" checkout -- "$O" "$F" "${F%.h}.cpp" "$H"; fi   # (an older one of ours)
  python3 - "$O" "$F" "$H" <<'PY' || { echo "couldn't put the sound's fix into JUCE: $O"; exit 1; }
import sys
class File:
    def __init__(self, p):
        self.p = p; s = open(p, newline='').read(); self.nl = '\r\n' if '\r\n' in s else '\n'; self.s = s.replace('\r\n', '\n')
    def put(self, a, b):
        if self.s.count(a) != 1: sys.exit(f"{self.s.count(a)} times instead of once: {a}")
        self.s = self.s.replace(a, b)
    def write(self): open(self.p, 'w', newline='').write(self.s.replace('\n', self.nl))
o, f = File(sys.argv[1]), File(sys.argv[2])
put = o.put
put('class OboeAudioIODevice final : public AudioIODevice\n', """// (Euclid: the way out, 5. What the app asks for, and what came of it. App.h says the same)
struct EuclidStream
{
    static std::atomic<int> nearMs, farMs, wanted, roomy, more;             // ms of room where Android gives a quick stream, and where it doesn't; a way out by its number (0: as Android likes); 1: no quick stream; 1: more room, now
    static std::atomic<int> size, capacity, burst, quick, device, opened;   // all in frames of the sound's own rate
};
std::atomic<int> EuclidStream::nearMs { 22 }, EuclidStream::farMs { 120 }, EuclidStream::wanted { 0 }, EuclidStream::roomy { 0 }, EuclidStream::more { 0 };
std::atomic<int> EuclidStream::size { 0 }, EuclidStream::capacity { 0 }, EuclidStream::burst { 0 }, EuclidStream::quick { 1 }, EuclidStream::device { 0 }, EuclidStream::opened { 0 };

// (Euclid: a thread of Oboe's own that asks Java something is bound to it from then on, and has to let go before it ends, or Android may end the app)
extern JavaVM* androidJNIJavaVM;
struct EuclidLetsGo
{
    EuclidLetsGo()   { void* env = nullptr; mine = androidJNIJavaVM != nullptr && androidJNIJavaVM->GetEnv (&env, JNI_VERSION_1_2) != JNI_OK; }
    ~EuclidLetsGo()  { if (mine) androidJNIJavaVM->DetachCurrentThread(); }
    bool mine = false;
};

extern std::atomic<int> euclidErrorThreads;   // (Euclid: AudioStreamAAudio.cpp has it: Oboe's threads that are busy with a stream Android took away)

class OboeAudioIODevice final : public AudioIODevice
""")
put("""        // providing a callback is required on some devices to get a FAST track, so we pass an
""", """        if (bufferSizeHint > 0) return bufferSizeHint;   // (Euclid: no stream is opened only to ask. EuclidStream says how much room there is)

        // providing a callback is required on some devices to get a FAST track, so we pass an
""")
put("""                    int32 sampleRateIn, int32 bufferSize,
                    oboe::AudioStreamCallback* callbackIn = nullptr)
        {
            open (deviceId, direction, sharingMode, channelCount,
                  format, sampleRateIn, bufferSize, callbackIn);
""", """                    int32 sampleRateIn, int32 bufferSize,
                    oboe::AudioStreamCallback* callbackIn = nullptr,
                    bool theSound = false)
        {
            open (deviceId, direction, sharingMode, channelCount,
                  format, sampleRateIn, bufferSize, callbackIn, theSound);
""")
put("""                   int32 newSampleRate, int32 newBufferSize,
                   oboe::AudioStreamCallback* newCallback = nullptr)
""", """                   int32 newSampleRate, int32 newBufferSize,
                   oboe::AudioStreamCallback* newCallback = nullptr,
                   bool theSound = false)
""")
put("""            openResult = builder.openStream (stream);
""", """            const int wanted = theSound ? EuclidStream::wanted.load() : 0;
            if (wanted > 0) builder.setDeviceId (wanted);

            openResult = builder.openStream (stream);

            if (wanted > 0 && openResult != oboe::Result::OK)   // (Euclid: it has just gone away)
            {
                builder.setDeviceId (oboe::kUnspecified);
                openResult = builder.openStream (stream);
            }

            // Euclid: Android gives no quick stream here (Bluetooth, a TV), or the quick one ran dry too often: once more, with room
            const int far = (int) ((int64) newSampleRate * EuclidStream::farMs / 1000);
            bool quick = true;

            if (theSound && openResult == oboe::Result::OK && stream != nullptr)
            {
                const bool got = stream->getPerformanceMode() == oboe::PerformanceMode::LowLatency;

                if (! got || EuclidStream::roomy != 0)
                {
                    stream->close();
                    stream = nullptr;
                    quick = false;
                    builder.setPerformanceMode (got ? oboe::PerformanceMode::None : oboe::PerformanceMode::LowLatency);
                    builder.setSharingMode (oboe::SharingMode::Shared);
                    builder.setSampleRateConversionQuality (oboe::SampleRateConversionQuality::None);   // (Android does that, and counts in our rate)
                    builder.setBufferCapacityInFrames (far * 2);
                    openResult = builder.openStream (stream);

                    if (openResult != oboe::Result::OK)   // rather the first one than none
                    {
                        quick = got;
                        builder.setPerformanceMode (oboe::PerformanceMode::LowLatency);
                        builder.setSharingMode (sharingMode);
                        builder.setSampleRateConversionQuality (oboe::SampleRateConversionQuality::Medium);
                        builder.setBufferCapacityInFrames (oboe::kUnspecified);
                        openResult = builder.openStream (stream);
                    }
                }
            }
""")
put("""            if (stream != nullptr && newBufferSize != 0)
            {
""", """            if (theSound && stream != nullptr && openResult == oboe::Result::OK)
            {
                const int burst = jmax (1, stream->getFramesPerBurst()), capacity = stream->getBufferCapacityInFrames();
                const int near = (int) ((int64) newSampleRate * EuclidStream::nearMs / 1000);
                // (fetched in big pieces, all of the room is used: one piece is played while the next is made)
                stream->setBufferSizeInFrames (quick ? jmax (near, burst * 2) : burst * 3 > far ? capacity : far);
                EuclidStream::quick = quick ? 1 : 0;    EuclidStream::burst = burst;
                EuclidStream::capacity = capacity;      EuclidStream::size = stream->getBufferSizeInFrames();
                EuclidStream::device = stream->getDeviceId();
                EuclidStream::more = 0;                 ++EuclidStream::opened;
                stream->setPerformanceHintEnabled (true);
            }
            else if (stream != nullptr && newBufferSize != 0)
            {
""")
put("""                                            sampleRateToUse,
                                            bufferSizeToUse,
                                            this))
""", """                                            sampleRateToUse,
                                            bufferSizeToUse,
                                            this, true))
""")
put("""        void stop() override
        {
            const SpinLock::ScopedLockType lock { audioCallbackMutex };

            inputStream  = nullptr;
""", """        void stop() override
        {
            // Euclid: Android took the stream away, and a thread of Oboe's is about to open another in here: it finishes first.
            // And once more when the streams are gone: Android can take one away while it's being closed, and that thread asks this session too
            stopping = true;
            auto letThemFinish = [] { for (int i = 0; euclidErrorThreads.load() > 0 && i < 600; ++i) Thread::sleep (5); };
            const struct Then { decltype (letThemFinish)& f; ~Then() { f(); } } then { letThemFinish };
            letThemFinish();

            const SpinLock::ScopedLockType lock { audioCallbackMutex };

            inputStream  = nullptr;
""")
put("""            if (inputStream != nullptr)
                inputStream->start();

            outputStream->start();
""", """            const ScopedLock notMeanwhile { streamRestartMutex };   // (Euclid: Oboe's thread may be about to put another stream here)

            if (inputStream != nullptr)
                inputStream->start();

            outputStream->start();
""")
put("""                const SpinLock::ScopedTryLockType streamRestartLock { streamRestartMutex };

                if (streamRestartLock.isLocked())
                {
""", """                const ScopedLock streamRestartLock { streamRestartMutex };   // (Euclid: it waits for start(), or there would be no stream at all afterwards)

                if (! stopping)
                {
""")
put("""                               outputStreamSampleBuffer.getArrayOfWritePointers(), numOutputChannels,
                               numFrames);
""", """                               outputStreamSampleBuffer.getArrayOfWritePointers(), numOutputChannels,
                               numFrames);

                // Euclid: the sound ran dry, and the app asks for more room: as much as there is, step by step, without a stop
                if (EuclidStream::more.exchange (0) > 0)
                {
                    const int was = stream->getBufferSizeInFrames();
                    stream->setBufferSizeInFrames (was + jmax (was / 2, stream->getFramesPerBurst()));
                    EuclidStream::size = stream->getBufferSizeInFrames();
                }
""")
put("""                if (! referringDirectlyToOboeData)
                    outputStreamSampleBuffer.clear();
""", """                if (! referringDirectlyToOboeData)
                {
                    outputStreamSampleBuffer.setSize (numOutputChannels, numFrames, false, false, true);   // (Euclid: never more than there's room for. It keeps what it has, so nothing is asked of the system here)
                    outputStreamSampleBuffer.clear();
                }
""")
put("""                if (isOutputLatencyDetectionSupported)
                    outputLatency = getLatencyFor (*outputStream);
            }

            return oboe::DataCallbackResult::Continue;
""", """                if (isOutputLatencyDetectionSupported)
                    outputLatency = getLatencyFor (*outputStream);
            }
            else if (stream != nullptr)
            {
                zeromem (audioData, (size_t) numFrames * (size_t) numOutputChannels * sizeof (SampleType));   // (Euclid: not what was in there before)
            }

            return oboe::DataCallbackResult::Continue;
""")
put("""        void onErrorAfterClose (oboe::AudioStream* stream, oboe::Result error) override
        {
            // only output stream should be the master stream receiving callbacks
            jassert (stream->getDirection() == oboe::Direction::Output);

            JUCE_OBOE_LOG ("Oboe stream onErrorAfterClose(): " + getOboeString (error));

            if (error == oboe::Result::ErrorDisconnected)
            {
""", """        void onErrorAfterClose (oboe::AudioStream* stream, oboe::Result error) override
        {
            const EuclidLetsGo letsGo;

            // only output stream should be the master stream receiving callbacks
            jassert (stream->getDirection() == oboe::Direction::Output);

            JUCE_OBOE_LOG ("Oboe stream onErrorAfterClose(): " + getOboeString (error));

            if (error == oboe::Result::ErrorDisconnected && ! stopping)
            {
                EuclidStream::wanted = 0; EuclidStream::roomy = 0;   // (Euclid: another way out, as Android likes. The app sees that it changed)

""")
put("""                                                        sampleRate,
                                                        bufferSize,
                                                        this));

                    outputStream->start();
""", """                                                        sampleRate,
                                                        bufferSize,
                                                        this, true));

                    if (numOutputChannels > 1)   // (Euclid: as big as this one can ask for, before it does)
                        outputStreamSampleBuffer.setSize (numOutputChannels, jmax (1, getBufferCapacityInFrames (false)));

                    outputStream->start();
""")
put("""        SpinLock audioCallbackMutex, streamRestartMutex;
""", """        SpinLock audioCallbackMutex;
        CriticalSection streamRestartMutex;
        std::atomic<bool> stopping { false };
""")
f.put("""        return mChildStream->setBufferSizeInFrames(requestedFrames);
""", """        // (Euclid: asked for and told in this stream's own rate, not in the device's. 1024 at 48000 were 10.7 ms on a device of 96000)
        auto got = mChildStream->setBufferSizeInFrames(static_cast<int32_t>(requestedFrames / mRateScaler + 0.5));
        return got ? ResultWithValue<int32_t>(static_cast<int32_t>(got.value() * mRateScaler + 0.5)) : got;
""")
f.put("""        mBufferSizeInFrames = mChildStream->getBufferSizeInFrames();
""", """        mBufferSizeInFrames = static_cast<int32_t>(mChildStream->getBufferSizeInFrames() * mRateScaler + 0.5);
""")
c = File(sys.argv[2].replace('.h', '.cpp'))
c.put("""    mRateScaler = ((double) getSampleRate()) / mChildStream->getSampleRate();
""", """    mRateScaler = ((double) getSampleRate()) / mChildStream->getSampleRate();
    mBufferCapacityInFrames = static_cast<int32_t>(mChildStream->getBufferCapacityInFrames() * mRateScaler + 0.5);   // (Euclid: in this stream's own rate)
""")
f.put("""        return mChildStream->requestStart();
""", """        mChildStream->setPerformanceHintEnabled(isPerformanceHintEnabled());   // (Euclid: it's that one's thread)
        return mChildStream->requestStart();
""")
h = File(sys.argv[3])
h.put("""            int64_t targetDurationNanos = (mFramesPerBurst * 1e9) / getSampleRate();
""", """            int64_t targetDurationNanos = (mFramesPerBurst * 0.4e9) / getSampleRate();   // (Euclid: well before it's due. Asked for all the time there is, Android keeps it where it only just manages)
""")
h.put("""static void oboe_aaudio_error_thread_proc_common(AudioStreamAAudio *oboeStream,
""", """// (Euclid: how many of these threads there are, from before each one starts until it asks the app nothing more. JUCE's session waits for them before it goes)
#include <atomic>
namespace juce { std::atomic<int> euclidErrorThreads { 0 }; }
struct EuclidThreadOver { ~EuclidThreadOver() { --juce::euclidErrorThreads; } };

static void oboe_aaudio_error_thread_proc_common(AudioStreamAAudio *oboeStream,
""")
h.put("""    AudioStreamErrorCallback *errorCallback = oboeStream->getErrorCallback();
    if (errorCallback == nullptr) return; // should be impossible
""", """    const EuclidThreadOver over;
    AudioStreamErrorCallback *errorCallback = oboeStream->getErrorCallback();
    if (errorCallback == nullptr) return; // should be impossible
""")
h.put("""        std::thread t(oboe_aaudio_error_thread_proc_shared, sharedStream, oboeResult);
""", """        ++juce::euclidErrorThreads;
        std::thread t(oboe_aaudio_error_thread_proc_shared, sharedStream, oboeResult);
""")
h.put("""        std::thread t(oboe_aaudio_error_thread_proc, oboeStream, oboeResult);
""", """        ++juce::euclidErrorThreads;
        std::thread t(oboe_aaudio_error_thread_proc, oboeStream, oboeResult);
""")
f.write(); c.write(); h.write(); o.write()
PY
fi
