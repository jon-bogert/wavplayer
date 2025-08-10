#include <iostream>
#include <cmath>
#include <portaudio/portaudio.h>

#include <fstream>
#include <vector>
#include <mutex>

#define SAMPLE_RATE 44100
#define BUFFER_SIZE 1048576

enum class AudioFormat : uint16_t
{
    PCM = 1,
    IEEE = 3
};

struct WavHeader
{
    uint32_t fileIdentifier;
    uint32_t fileSize; // Minus 8 bytes
    uint32_t format;

    uint32_t formatIdentifier;
    uint32_t blockSize;
    AudioFormat audioFormat;
    uint16_t numChannels;
    uint32_t sampleRate;
    uint32_t bytesPerSecond;
    uint16_t bytesPerBlock;
    uint16_t bitsPerSample;

    std::string FileIdentifier()
    {
        std::string result;
        result.resize(4);
        memcpy(result.data(), &fileIdentifier, 4);
        return result;
    }
    std::string FormatIdentifier()
    {
        std::string result;
        result.resize(4);
        memcpy(result.data(), &formatIdentifier, 4);
        return result;
    }
    std::string Format()
    {
        std::string result;
        result.resize(4);
        memcpy(result.data(), &format, 4);
        return result;
    }
};

bool isReady = false;
bool endOfFile = false;
bool endPlayback = false;
std::mutex mut;

std::vector<float>* frontBuffer;
std::vector<float>* backBuffer;
bool lastBuffer = false;
size_t blocksPlayed = 0;

static int AudioCallback(const void* inputBuffer, void* outputBuffer,
                           unsigned long framesPerBuffer,
                           const PaStreamCallbackTimeInfo* timeInfo,
                           PaStreamCallbackFlags statusFlags,
                           void* userData)
{
    float* out = (float*)outputBuffer;

    for (unsigned long i = 0; i < framesPerBuffer * 2; i++)
	{
        if (blocksPlayed >= frontBuffer->size())
        {
            std::lock_guard<std::mutex> lock(mut);
            if (!isReady && endOfFile)
            {
                endPlayback = true;
                return paContinue;
            }
            else if (!isReady)
            {
                throw std::exception("back buffer was not ready");
            }

            blocksPlayed = 0;
            isReady = false;

            auto* tmp = frontBuffer;
            frontBuffer = backBuffer;
            backBuffer = tmp;
        }
        *out++ = (*frontBuffer)[blocksPlayed++];
    }

    return paContinue;
}

PaError err;
PaStream* stream;

void Start()
{
    err = Pa_Initialize();
    if (err != paNoError)
    {
        std::cerr << "PortAudio error: " << Pa_GetErrorText(err) << std::endl;
        return;
    }

    err = Pa_OpenDefaultStream(&stream, 0, 2, paFloat32, SAMPLE_RATE, 256, AudioCallback, nullptr);
    if (err != paNoError)
    {
        std::cerr << "PortAudio error: " << Pa_GetErrorText(err) << std::endl;
        Pa_Terminate();
        return;
    }

    err = Pa_StartStream(stream);
    if (err != paNoError)
    {
        std::cerr << "PortAudio error: " << Pa_GetErrorText(err) << std::endl;
        Pa_CloseStream(stream);
        Pa_Terminate();
        return;
    }
}

void Stop()
{
    err = Pa_StopStream(stream);
    if (err != paNoError)
    {
        std::cerr << "PortAudio error: " << Pa_GetErrorText(err) << std::endl;
    }

    err = Pa_CloseStream(stream);
    if (err != paNoError)
    {
        std::cerr << "PortAudio error: " << Pa_GetErrorText(err) << std::endl;
    }

    Pa_Terminate();
}

int main()
{

    std::ifstream file("forest_loop.wav", std::ios::binary);
    WavHeader header;
    file.read(reinterpret_cast<char*>(&header), sizeof(WavHeader));

    std::cout << header.FileIdentifier() << std::endl
        << header.fileSize / 1048576.f << " MB" << std::endl
        << header.Format() << std::endl
        << header.FormatIdentifier() << std::endl
        << header.blockSize << std::endl
        << ((header.audioFormat == AudioFormat::PCM) ? "PCM" : "IEEE") << std::endl
        << header.numChannels << std::endl
        << header.sampleRate << std::endl
        << header.bytesPerSecond << std::endl
        << header.bytesPerBlock << std::endl
        << header.bitsPerSample << std::endl << std::endl;

    uint32_t dataIdentifier;
    file.read(reinterpret_cast<char*>(&dataIdentifier), 4);
    if (dataIdentifier != 0x61746164)
    {
        std::cout << "Next is not data chunk" << std::endl;
        return 1;
    }

    uint32_t dataSize;
    file.read(reinterpret_cast<char*>(&dataSize), 4);

    std::cout << "Data Size: " << dataSize << std::endl;

    frontBuffer = new std::vector<float>();
    backBuffer = new std::vector<float>();

    frontBuffer->resize(BUFFER_SIZE);
    backBuffer->resize(BUFFER_SIZE);

    uint32_t bytesRead = 0;

    for (size_t i = 0; i < BUFFER_SIZE; ++i)
    {
        if (bytesRead + (i * 2) >= dataSize)
        {
            (*frontBuffer)[i] = 0.f;
            continue;
        }

        int16_t block;
        file.read(reinterpret_cast<char*>(&block), 2);
        (*frontBuffer)[i] = static_cast<float>(block) / INT16_MAX;
    }

    bytesRead += BUFFER_SIZE * 2;
    if (bytesRead >= dataSize)
        endOfFile = true;

    Start();

    while (!endOfFile)
    {
        if (isReady)
            continue;

        std::lock_guard<std::mutex> lock(mut);
        for (size_t i = 0; i < BUFFER_SIZE; ++i)
        {
            if (bytesRead + (i * 2) >= dataSize)
            {
                (*backBuffer)[i] = 0.f;
                continue;
            }

            int16_t block;
            file.read(reinterpret_cast<char*>(&block), 2);
            (*backBuffer)[i] = static_cast<float>(block) / INT16_MAX;
        }

        bytesRead += BUFFER_SIZE * 2;
        isReady = true;
        if (bytesRead >= dataSize)
            endOfFile = true;
    }

    while (!endPlayback) {}

    delete frontBuffer;
    delete backBuffer;

    Stop();
    
    return 0;
}