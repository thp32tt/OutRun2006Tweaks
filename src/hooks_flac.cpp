#include "hook_mgr.hpp"
#include "plugin.hpp"
#include "game_addrs.hpp"
#include <mmiscapi.h>
#include <mmreg.h>
#include <fstream>
#include <charconv>
#include <cstdint>
#include <limits>
#include <new>
#include <stdexcept>
#include <string_view>
#include <FLAC/stream_decoder.h>

namespace Settings
{
	Setting<bool> AllowFLAC{ "Audio", "AllowFLAC", true,
		"Adds support for FLAC to the games BGM loader. FLACs should use the same filename as the original OGG, "
		"eg. \"Sound\\14_Rush_a_Difficulty_1989.flac\"." };
}

// CWaveFile class used in C2C, seems based on DirectX DXUTsound.cpp code
class CWaveFile
{
public:
    virtual ~CWaveFile() = 0;
    virtual HRESULT Open(LPSTR strFileName, WAVEFORMATEX* a3, DWORD dwFlags) = 0;
    virtual HRESULT OpenFromMemory(BYTE* pbData, ULONG ulDataSize, WAVEFORMATEX* pwfx, DWORD dwFlags) = 0;
    virtual HRESULT Close() = 0;
    virtual HRESULT Read(BYTE* pBuffer, DWORD dwSizeToRead, DWORD* pdwSizeRead) = 0;
    virtual HRESULT Write(UINT nSizeToWrite, BYTE* pbSrcData, UINT* pnSizeWrote) = 0;
    virtual int GetSize() = 0;
    virtual HRESULT ResetFile() = 0;

    WAVEFORMATEX* m_pwfx_4;
    DWORD m_dwSize_8;
    HMMIO m_hmmio_C;
    MMCKINFO m_ck_10;
    MMCKINFO m_ckRiff_24;
    MMIOINFO m_mmioinfoOut_38;
    DWORD m_dwFlags_80;
    BOOL m_bIsReadingFromMemory_84;
    BYTE* m_pbData_88;
    BYTE* m_pbDataCur_8C;
    ULONG m_ulDataSize_90;
    CHAR* m_pResourceBuffer_94;
};

CWaveFile::~CWaveFile() {}

class CFLACFile : public CWaveFile
{
public:
    CFLACFile();
    ~CFLACFile();
    bool PrepareGameOpen(LPSTR filename);
    HRESULT Open(LPSTR strFileName, WAVEFORMATEX* a3, DWORD dwFlags);
    HRESULT OpenFromMemory(BYTE* pbData, ULONG ulDataSize, WAVEFORMATEX* pwfx, DWORD dwFlags);
    HRESULT Close();
    HRESULT Read(BYTE* pBuffer, DWORD dwSizeToRead, DWORD* pdwSizeRead);
    HRESULT Write(UINT nSizeToWrite, BYTE* pbSrcData, UINT* pnSizeWrote);
    int GetSize();
    HRESULT ResetFile();

private:
    WAVEFORMATEX m_format{};
    bool m_prepared = false;
    bool m_bufferFailed = false;
    FLAC__StreamDecoder* m_pDecoder;
    std::vector<BYTE> m_pDecodedData;
    DWORD m_dwDecodedDataSize;
    DWORD m_dwCurrentPosition;

    FLAC__uint64 m_currentSample;
    FLAC__uint64 m_totalSamples = 0;

    bool m_loopEnabled;
    FLAC__uint64 m_loopStart;
    FLAC__uint64 m_loopEnd;

    // FLAC callbacks
    static FLAC__StreamDecoderWriteStatus WriteCallback(const FLAC__StreamDecoder* decoder, const FLAC__Frame* frame, const FLAC__int32* const buffer[], void* client_data);
    static void MetadataCallback(const FLAC__StreamDecoder* decoder, const FLAC__StreamMetadata* metadata, void* client_data);
    static void ErrorCallback(const FLAC__StreamDecoder* decoder, FLAC__StreamDecoderErrorStatus status, void* client_data);

    // Helper functions
    HRESULT DecodeFile();
    bool PrepareBuffer(std::uint64_t bytes, bool reserveOnly) noexcept;
    bool SeekToSample(FLAC__uint64 sample);
};

CFLACFile::CFLACFile() : CWaveFile{}, m_pDecoder(NULL), m_dwDecodedDataSize(0), m_dwCurrentPosition(0), m_loopEnabled(false), m_currentSample(0)
{
}

CFLACFile::~CFLACFile()
{
    Close();
}

HRESULT CFLACFile::Open(LPSTR strFileName, WAVEFORMATEX* pwfx, DWORD dwFlags)
{
    // The retail caller ignores Open's HRESULT. Prepare the first frame
    // before publishing this object; its immediately following Open consumes
    // that prepared stream without opening/decoding the file twice.
    if (m_prepared)
    {
        m_prepared = false;
        return S_OK;
    }
    Close();
    // Initialize FLAC decoder
    m_pDecoder = FLAC__stream_decoder_new();
    if (m_pDecoder == NULL)
        return E_FAIL;

    // Set up callbacks
    FLAC__stream_decoder_set_metadata_ignore_all(m_pDecoder);
    FLAC__stream_decoder_set_metadata_respond(m_pDecoder, FLAC__METADATA_TYPE_STREAMINFO);
    FLAC__stream_decoder_set_metadata_respond(m_pDecoder, FLAC__METADATA_TYPE_VORBIS_COMMENT);
    if (FLAC__stream_decoder_init_file(m_pDecoder, strFileName, WriteCallback, MetadataCallback, ErrorCallback, this)
        != FLAC__STREAM_DECODER_INIT_STATUS_OK)
        return E_FAIL;

    // Decode metadata and the first frame; Read decodes the rest on demand.
    return DecodeFile();
}

bool CFLACFile::PrepareGameOpen(LPSTR filename)
{
    m_prepared = SUCCEEDED(Open(filename, nullptr, 1));
    return m_prepared;
}

HRESULT CFLACFile::OpenFromMemory(BYTE* pbData, ULONG ulDataSize, WAVEFORMATEX* pwfx, DWORD dwFlags)
{
    OutputDebugString("CFLACFile::OpenFromMemory not implementamundo");
    return 0;
}

HRESULT CFLACFile::Read(BYTE* pBuffer, DWORD dwSizeToRead, DWORD* pdwSizeRead)
{
    if (pdwSizeRead)
        *pdwSizeRead = 0;
    if (m_bufferFailed)
        return E_OUTOFMEMORY;
    if (m_pDecodedData.empty())
        return E_FAIL;

    DWORD dwRead = 0;
    DWORD dwRemaining = dwSizeToRead;

    while (dwRemaining > 0)
    {
        // Check if we've reached the loop end
        if (m_loopEnabled && m_currentSample >= m_loopEnd)
        {
            // Seek back to loop start
            if (!SeekToSample(m_loopStart))
                break;
        }

        DWORD numRead = dwRemaining;
        if (m_loopEnabled)
        {
            FLAC__uint64 samplesUntilLoopEnd = m_loopEnd - m_currentSample;
            DWORD bytesUntilLoopEnd = static_cast<DWORD>(samplesUntilLoopEnd * m_pwfx_4->nBlockAlign);
            numRead = min(bytesUntilLoopEnd, numRead);
        }

        while (numRead > m_dwDecodedDataSize - m_dwCurrentPosition)
        {
            if (FLAC__stream_decoder_get_state(m_pDecoder) == FLAC__STREAM_DECODER_END_OF_STREAM)
                break;

            // Try to read two frames at a time, hopefully reduce any skipping...
            if (!FLAC__stream_decoder_process_single(m_pDecoder))
                break;

            if (!FLAC__stream_decoder_process_single(m_pDecoder))
                break;
        }

        if (m_bufferFailed)
        {
            if (pdwSizeRead)
                *pdwSizeRead = dwRead;
            return E_OUTOFMEMORY;
        }
        DWORD dwAvailable = m_dwDecodedDataSize - m_dwCurrentPosition;
        DWORD dwToRead = min(dwAvailable, numRead);
        if (dwToRead == 0)
            break;

        memcpy(pBuffer + dwRead, m_pDecodedData.data() + m_dwCurrentPosition, dwToRead);
        m_dwCurrentPosition += dwToRead;
        m_currentSample += dwToRead / m_pwfx_4->nBlockAlign;
        dwRead += dwToRead;
        dwRemaining -= dwToRead;
    }

    if (pdwSizeRead)
        *pdwSizeRead = dwRead;

    return S_OK;
}

bool CFLACFile::SeekToSample(FLAC__uint64 sample)
{
    m_currentSample = sample;
    m_dwCurrentPosition = static_cast<DWORD>(sample * m_pwfx_4->nBlockAlign);
    return true;
}

HRESULT CFLACFile::Write(UINT nSizeToWrite, BYTE* pbSrcData, UINT* pnSizeWrote)
{
    OutputDebugString("Negatory on the CFLACFile::Write");
    return 0;
}

int CFLACFile::GetSize()
{
    return this->m_dwSize_8;
}

HRESULT CFLACFile::Close()
{
    if (m_pDecoder)
    {
        FLAC__stream_decoder_finish(m_pDecoder);
        FLAC__stream_decoder_delete(m_pDecoder);
        m_pDecoder = NULL;
    }

    m_prepared = false;
    m_bufferFailed = false;
    m_loopEnabled = false;
    m_currentSample = 0;
    m_totalSamples = 0;
    m_pwfx_4 = nullptr;
    m_dwSize_8 = 0;
    std::vector<BYTE>().swap(m_pDecodedData);
    m_dwDecodedDataSize = 0;
    m_dwCurrentPosition = 0;

    return S_OK;
}

HRESULT CFLACFile::ResetFile()
{
    m_dwCurrentPosition = 0;
    return S_OK;
}

HRESULT CFLACFile::DecodeFile()
{
    if (!FLAC__stream_decoder_process_until_end_of_metadata(m_pDecoder))
        return E_FAIL;

    if (m_bufferFailed)
        return E_OUTOFMEMORY;
    if (!m_pwfx_4 || !FLAC__stream_decoder_process_single(m_pDecoder) || m_pDecodedData.empty())
        return m_bufferFailed ? E_OUTOFMEMORY : E_FAIL;

    return S_OK;
}

bool CFLACFile::PrepareBuffer(std::uint64_t bytes, bool reserveOnly) noexcept
{
    // Both the game cursor and the decoded byte count are DWORDs. Check the
    // wide value *before* narrowing to size_t on the x86 game build.
    if (bytes <= (std::numeric_limits<DWORD>::max)() && bytes <= m_pDecodedData.max_size())
    {
        try
        {
            if (reserveOnly)
                m_pDecodedData.reserve(static_cast<size_t>(bytes));
            else
                m_pDecodedData.resize(static_cast<size_t>(bytes));
            return true;
        }
        catch (const std::bad_alloc&) {}
        catch (const std::length_error&) {}
    }
    m_bufferFailed = true;
    return false;
}

FLAC__StreamDecoderWriteStatus CFLACFile::WriteCallback(const FLAC__StreamDecoder* decoder, const FLAC__Frame* frame, const FLAC__int32* const buffer[], void* client_data)
{
    CFLACFile* pThis = static_cast<CFLACFile*>(client_data);

    const unsigned int bps = frame->header.bits_per_sample;
    if (!pThis->m_pwfx_4 || (bps != 16 && bps != 24 && bps != 32) ||
        bps != pThis->m_pwfx_4->wBitsPerSample ||
        frame->header.channels != pThis->m_pwfx_4->nChannels)
        return FLAC__STREAM_DECODER_WRITE_STATUS_ABORT;

    const auto totalBytes = static_cast<std::uint64_t>(frame->header.blocksize) *
        pThis->m_pwfx_4->nBlockAlign;
    if (pThis->m_bufferFailed ||
        !pThis->PrepareBuffer(pThis->m_dwDecodedDataSize + totalBytes, false))
        return FLAC__STREAM_DECODER_WRITE_STATUS_ABORT;

    // Append decoded FLAC samples to m_pDecodedData
    unsigned char* outBuffer = pThis->m_pDecodedData.data() + pThis->m_dwDecodedDataSize;

    for (unsigned int i = 0; i < frame->header.blocksize; i++)
    {
        for (unsigned int channel = 0; channel < frame->header.channels; channel++)
        {
            FLAC__int32 sample = buffer[channel][i];

            // Handle different bit depths
            switch (bps) {
            case 16:
            {
                INT16 pcm = static_cast<INT16>(max(-32768, min(32767, sample)));
                *(INT16*)outBuffer = pcm;
                outBuffer += sizeof(INT16);
            }
            break;
            case 24:
            {
                outBuffer[0] = (sample & 0xFF);
                outBuffer[1] = ((sample >> 8) & 0xFF);
                outBuffer[2] = ((sample >> 16) & 0xFF);
                outBuffer += 3;
            }
            break;
            case 32:
                *(FLAC__int32*)outBuffer = sample;
                outBuffer += sizeof(FLAC__int32);
                break;
            default:
                // Unsupported bit depth
                return FLAC__STREAM_DECODER_WRITE_STATUS_ABORT;
            }
        }
    }

    pThis->m_dwDecodedDataSize += static_cast<DWORD>(totalBytes);

    return FLAC__STREAM_DECODER_WRITE_STATUS_CONTINUE;
}

// Vorbis comments carry a counted byte field, not a trusted C string.
static bool ParseFlacLoopSample(std::string_view text, std::uint64_t& sample) noexcept
{
    if (text.empty())
        return false;
    const char* end = text.data() + text.size();
    const auto result = std::from_chars(text.data(), end, sample);
    return result.ec == std::errc{} && result.ptr == end;
}

void CFLACFile::MetadataCallback(const FLAC__StreamDecoder* decoder, const FLAC__StreamMetadata* metadata, void* client_data)
{
    CFLACFile* pThis = static_cast<CFLACFile*>(client_data);

    if (metadata->type == FLAC__METADATA_TYPE_STREAMINFO)
    {
        // Fill in WAVEFORMATEX structure
        pThis->m_pwfx_4 = &pThis->m_format;
        pThis->m_pwfx_4->wFormatTag = WAVE_FORMAT_PCM;
        pThis->m_pwfx_4->nChannels = metadata->data.stream_info.channels;
        pThis->m_pwfx_4->nSamplesPerSec = metadata->data.stream_info.sample_rate;
        pThis->m_pwfx_4->wBitsPerSample = metadata->data.stream_info.bits_per_sample;
        pThis->m_pwfx_4->nBlockAlign = (pThis->m_pwfx_4->nChannels * pThis->m_pwfx_4->wBitsPerSample) / 8;
        pThis->m_pwfx_4->nAvgBytesPerSec = pThis->m_pwfx_4->nSamplesPerSec * pThis->m_pwfx_4->nBlockAlign;
        pThis->m_pwfx_4->cbSize = 0;

        // Pre-allocate buffer for decoded data
        const FLAC__uint64 totalSamples = metadata->data.stream_info.total_samples;
        pThis->m_totalSamples = totalSamples;
        pThis->m_loopEnabled = false;
        // STREAMINFO total_samples is at most 36 bits. Unknown (zero) is
        // valid; grow on demand inside the same nonthrowing callback guard.
        const auto bytes = totalSamples * pThis->m_format.nBlockAlign;
        if (pThis->PrepareBuffer(bytes, true))
            pThis->m_dwSize_8 = static_cast<DWORD>(bytes);
    }
    else if (metadata->type == FLAC__METADATA_TYPE_VORBIS_COMMENT)
    {
        std::optional<std::uint64_t> loop_start;
        std::optional<std::uint64_t> loop_length;
        std::optional<std::uint64_t> loop_end;
        for (unsigned i = 0; i < metadata->data.vorbis_comment.num_comments; ++i)
        {
            const auto& comment = metadata->data.vorbis_comment.comments[i];
            if (!comment.entry)
                continue;
            const std::string_view tag(reinterpret_cast<const char*>(comment.entry),
                comment.length);
            const auto parseTag = [tag](std::string_view key,
                std::optional<std::uint64_t>& destination) noexcept
            {
                if (tag.size() < key.size() ||
                    _strnicmp(tag.data(), key.data(), key.size()) != 0)
                    return true;
                std::uint64_t value = 0;
                if (!ParseFlacLoopSample(tag.substr(key.size()), value))
                    return false;
                destination = value;
                return true;
            };
            if (!parseTag("LOOPSTART=", loop_start) ||
                !parseTag("LOOPLENGTH=", loop_length) ||
                !parseTag("LOOPEND=", loop_end))
                return; // Invalid optional metadata: play the track without its custom loop.
        }
        if (!loop_start || !pThis->m_totalSamples || *loop_start >= pThis->m_totalSamples)
            return;

        // Keep the existing loop-length convention without wraparound.
        if (loop_length)
        {
            if (!*loop_length || *loop_length > pThis->m_totalSamples - *loop_start)
                return;
            loop_end = *loop_start + *loop_length - 1;
        }
        if (!loop_end || *loop_end <= *loop_start || *loop_end > pThis->m_totalSamples)
            return;

        // The playback cursor and its sample-to-byte conversion are 32-bit.
        const auto bytesPerSample = pThis->m_pwfx_4->nBlockAlign;
        if (!bytesPerSample ||
            *loop_end > (std::numeric_limits<std::uint32_t>::max)() / bytesPerSample)
            return;
        pThis->m_loopStart = *loop_start;
        pThis->m_loopEnd = *loop_end;
        pThis->m_loopEnabled = true;
    }
}

void CFLACFile::ErrorCallback(const FLAC__StreamDecoder* decoder, FLAC__StreamDecoderErrorStatus status, void* client_data)
{
    // Log the error
    OutputDebugString("FLAC decoding error: ");
    OutputDebugString(FLAC__StreamDecoderErrorStatusString[status]);
    OutputDebugString("\n");
}

class AllowFLAC : public Hook
{
    inline static SafetyHookMid hook = {};
    static void destination(safetyhook::Context& ctx)
    {
        if (ctx.eax == 2)
        {
            // These are the same output/filename argument slots validated by
            // CreateStreaming before dispatch. On failure leave the original
            // E_INVALIDARG path untouched; never hand it an unusable decoder.
            const auto output = *reinterpret_cast<void**>(ctx.esp + 0x50);
            const auto filename = *reinterpret_cast<char**>(ctx.esp + 0x54);
            if (!output || !filename)
                return;
            CFLACFile* file = new (std::nothrow) CFLACFile();
            if (!file || !file->PrepareGameOpen(filename))
            {
                delete file;
                return;
            }
            ctx.eax = (uintptr_t)file;

            ctx.eip = 0x412008; // the code we hook heads toward end of function, move it back to the file loading part
        }
    }

public:
    std::string_view description() override
    {
        return "AllowFLAC";
    }

    bool validate() override
    {
        return Settings::AllowFLAC;
    }

    bool apply() override
    {
        hook = safetyhook::create_mid(Module::exe_ptr(0x120F4), destination);
        return !!hook;
    }

    static AllowFLAC instance;
};
AllowFLAC AllowFLAC::instance;
