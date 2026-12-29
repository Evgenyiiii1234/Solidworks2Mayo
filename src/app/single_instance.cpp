/****************************************************************************
** Copyright (c) 2016, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#include "single_instance.h"

#include <QtCore/QByteArray>
#include <QtCore/QElapsedTimer>
#include <QtCore/QMetaObject>

#include <algorithm>
#include <string>

#ifdef Q_OS_WIN
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  ifndef NOMINMAX
#    define NOMINMAX
#  endif
#  include <windows.h>
#endif

namespace Mayo {

namespace {

constexpr const char* kWakeupToken = "__MAYO_WAKEUP__";

QString sanitizeKey(const QString& rawKey)
{
    QString key = rawKey.trimmed();
    if (key.isEmpty())
        key = QStringLiteral("Solidworks2Mayo");

    for (QChar& ch : key) {
        if (ch == QLatin1Char('\\') || ch == QLatin1Char('/'))
            ch = QLatin1Char('_');
    }
    return key;
}

#ifdef Q_OS_WIN

std::wstring buildMutexName(const QString& key)
{
    return (QStringLiteral("Local\\") + key + QStringLiteral("_Mutex")).toStdWString();
}

std::wstring buildPipeName(const QString& key)
{
    return (QStringLiteral("\\\\.\\pipe\\") + key + QStringLiteral("_Pipe")).toStdWString();
}

HANDLE createServerPipe(const std::wstring& pipeName)
{
    DWORD pipeMode = PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT;
#ifdef PIPE_REJECT_REMOTE_CLIENTS
    pipeMode |= PIPE_REJECT_REMOTE_CLIENTS;
#endif
    return ::CreateNamedPipeW(
        pipeName.c_str(),
        PIPE_ACCESS_INBOUND | FILE_FLAG_OVERLAPPED,
        pipeMode,
        PIPE_UNLIMITED_INSTANCES,
        0,
        65536,
        0,
        nullptr
    );
}

#endif // Q_OS_WIN

} // namespace

SingleInstanceGuard::SingleInstanceGuard(const QString& uniqueKey, QObject* parent)
    : QObject(parent),
      m_uniqueKey(sanitizeKey(uniqueKey))
{
}

SingleInstanceGuard::~SingleInstanceGuard()
{
    m_stopRequested.store(true);

#ifdef Q_OS_WIN
    if (m_stopEvent)
        ::SetEvent(static_cast<HANDLE>(m_stopEvent));

    if (m_listenerThread.joinable())
        m_listenerThread.join();

    if (m_stopEvent) {
        ::CloseHandle(static_cast<HANDLE>(m_stopEvent));
        m_stopEvent = nullptr;
    }

    if (m_mutexHandle) {
        ::CloseHandle(static_cast<HANDLE>(m_mutexHandle));
        m_mutexHandle = nullptr;
    }
#endif
}

bool SingleInstanceGuard::tryAcquirePrimary()
{
    if (m_isPrimary)
        return true;

#ifdef Q_OS_WIN
    const std::wstring mutexName = buildMutexName(m_uniqueKey);
    HANDLE hMutex = ::CreateMutexW(nullptr, FALSE, mutexName.c_str());
    const DWORD lastErr = ::GetLastError();
    if (!hMutex)
        return false;

    if (lastErr == ERROR_ALREADY_EXISTS) {
        ::CloseHandle(hMutex);
        return false;
    }

    HANDLE hStopEvent = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!hStopEvent) {
        ::CloseHandle(hMutex);
        return false;
    }

    // Create the initial named pipe instance before returning true so secondary instances
    // launching immediately afterwards find the endpoint already listening.
    const std::wstring pipeName = buildPipeName(m_uniqueKey);
    HANDLE initialPipe = createServerPipe(pipeName);

    m_mutexHandle = hMutex;
    m_stopEvent = hStopEvent;
    m_stopRequested.store(false);
    m_isPrimary = true;

    m_listenerThread = std::thread(&SingleInstanceGuard::pipeServerLoop, this, static_cast<void*>(initialPipe));
    return true;
#else
    m_isPrimary = true;
    return true;
#endif
}

bool SingleInstanceGuard::sendOpenFilesToPrimary(const QStringList& filePaths, int timeoutMs) const
{
#ifdef Q_OS_WIN
    QByteArray payload;
    for (const QString& path : filePaths) {
        if (!path.isEmpty()) {
            payload.append(path.toUtf8());
            payload.append('\n');
        }
    }
    if (payload.isEmpty()) {
        payload.append(kWakeupToken);
        payload.append('\n');
    }

    const std::wstring pipeName = buildPipeName(m_uniqueKey);
    const int effectiveTimeoutMs = std::max(timeoutMs, 100);
    QElapsedTimer timer;
    timer.start();

    HANDLE hPipe = INVALID_HANDLE_VALUE;
    while (true) {
        hPipe = ::CreateFileW(
            pipeName.c_str(),
            GENERIC_WRITE,
            0,
            nullptr,
            OPEN_EXISTING,
            0,
            nullptr
        );
        if (hPipe != INVALID_HANDLE_VALUE)
            break;

        const DWORD err = ::GetLastError();
        const qint64 remaining = static_cast<qint64>(effectiveTimeoutMs) - timer.elapsed();
        if (remaining <= 0)
            return false;

        if (err == ERROR_PIPE_BUSY) {
            const DWORD waitMs = static_cast<DWORD>(std::min<qint64>(remaining, 200));
            ::WaitNamedPipeW(pipeName.c_str(), waitMs);
        }
        else if (err == ERROR_FILE_NOT_FOUND) {
            const DWORD sleepMs = static_cast<DWORD>(std::min<qint64>(remaining, 25));
            ::Sleep(sleepMs);
        }
        else {
            return false;
        }
    }

    const char* dataPtr = payload.constData();
    DWORD remainingBytes = static_cast<DWORD>(payload.size());
    bool writeOk = true;
    while (remainingBytes > 0) {
        DWORD bytesWritten = 0;
        if (!::WriteFile(hPipe, dataPtr, remainingBytes, &bytesWritten, nullptr) || bytesWritten == 0) {
            writeOk = false;
            break;
        }
        dataPtr += bytesWritten;
        remainingBytes -= bytesWritten;
    }

    if (writeOk)
        ::FlushFileBuffers(hPipe);

    ::CloseHandle(hPipe);
    return writeOk;
#else
    Q_UNUSED(filePaths);
    Q_UNUSED(timeoutMs);
    return false;
#endif
}

#ifdef Q_OS_WIN

void SingleInstanceGuard::pipeServerLoop(void* initialPipeHandle)
{
    const std::wstring pipeName = buildPipeName(m_uniqueKey);
    HANDLE hPipe = static_cast<HANDLE>(initialPipeHandle);
    HANDLE hStopEvent = static_cast<HANDLE>(m_stopEvent);
    HANDLE hIoEvent = ::CreateEventW(nullptr, TRUE, FALSE, nullptr);
    if (!hIoEvent) {
        if (hPipe != INVALID_HANDLE_VALUE && hPipe != nullptr)
            ::CloseHandle(hPipe);
        return;
    }

    constexpr int kMaxPayloadBytes = 4 * 1024 * 1024;
    constexpr DWORD kReadTimeoutMs = 5000;

    while (!m_stopRequested.load()) {
        if (hPipe == INVALID_HANDLE_VALUE || hPipe == nullptr) {
            hPipe = createServerPipe(pipeName);
            if (hPipe == INVALID_HANDLE_VALUE) {
                const DWORD waitRes = ::WaitForSingleObject(hStopEvent, 100);
                if (waitRes == WAIT_OBJECT_0)
                    break;
                continue;
            }
        }

        OVERLAPPED connectOv{};
        connectOv.hEvent = hIoEvent;
        ::ResetEvent(hIoEvent);

        BOOL connected = ::ConnectNamedPipe(hPipe, &connectOv);
        if (!connected) {
            const DWORD err = ::GetLastError();
            if (err == ERROR_IO_PENDING) {
                HANDLE waitHandles[2] = { hStopEvent, hIoEvent };
                const DWORD waitRes = ::WaitForMultipleObjects(2, waitHandles, FALSE, INFINITE);
                if (waitRes == WAIT_OBJECT_0) {
                    ::CancelIoEx(hPipe, &connectOv);
                    DWORD dummy = 0;
                    ::GetOverlappedResult(hPipe, &connectOv, &dummy, TRUE);
                    break;
                }
                else if (waitRes == WAIT_OBJECT_0 + 1) {
                    DWORD dummy = 0;
                    connected = ::GetOverlappedResult(hPipe, &connectOv, &dummy, FALSE);
                }
                else {
                    ::CancelIoEx(hPipe, &connectOv);
                    DWORD dummy = 0;
                    ::GetOverlappedResult(hPipe, &connectOv, &dummy, TRUE);
                    break;
                }
            }
            else if (err == ERROR_PIPE_CONNECTED) {
                connected = TRUE;
            }
            else {
                ::CloseHandle(hPipe);
                hPipe = INVALID_HANDLE_VALUE;
                continue;
            }
        }

        if (!connected) {
            ::DisconnectNamedPipe(hPipe);
            continue;
        }

        QByteArray payload;
        char buffer[4096];
        while (!m_stopRequested.load() && payload.size() < kMaxPayloadBytes) {
            OVERLAPPED readOv{};
            readOv.hEvent = hIoEvent;
            ::ResetEvent(hIoEvent);

            DWORD bytesRead = 0;
            BOOL readOk = ::ReadFile(hPipe, buffer, sizeof(buffer), &bytesRead, &readOv);
            if (!readOk) {
                const DWORD err = ::GetLastError();
                if (err == ERROR_IO_PENDING) {
                    HANDLE waitHandles[2] = { hStopEvent, hIoEvent };
                    const DWORD waitRes = ::WaitForMultipleObjects(2, waitHandles, FALSE, kReadTimeoutMs);
                    if (waitRes == WAIT_OBJECT_0 + 1) {
                        readOk = ::GetOverlappedResult(hPipe, &readOv, &bytesRead, FALSE);
                        if (!readOk)
                            break;
                    }
                    else {
                        ::CancelIoEx(hPipe, &readOv);
                        DWORD dummy = 0;
                        ::GetOverlappedResult(hPipe, &readOv, &dummy, TRUE);
                        break;
                    }
                }
                else {
                    break;
                }
            }

            if (bytesRead == 0)
                break;

            const int remainingCap = kMaxPayloadBytes - payload.size();
            const int toAppend = std::min(static_cast<int>(bytesRead), remainingCap);
            payload.append(buffer, toAppend);
        }

        ::DisconnectNamedPipe(hPipe);

        if (!m_stopRequested.load() && !payload.isEmpty())
            this->dispatchPayload(payload);
    }

    if (hPipe != INVALID_HANDLE_VALUE && hPipe != nullptr)
        ::CloseHandle(hPipe);

    ::CloseHandle(hIoEvent);
}

void SingleInstanceGuard::dispatchPayload(const QByteArray& payload)
{
    const QString decoded = QString::fromUtf8(payload);
    const QStringList rawLines = decoded.split(QLatin1Char('\n'), Qt::SkipEmptyParts);
    QStringList files;
    bool hasValidMessage = false;
    for (QString line : rawLines) {
        if (line.endsWith(QLatin1Char('\r')))
            line.chop(1);
        if (line.isEmpty())
            continue;

        hasValidMessage = true;
        if (line != QLatin1String(kWakeupToken))
            files.append(line);
    }

    if (!hasValidMessage || m_stopRequested.load())
        return;

    QMetaObject::invokeMethod(
        this,
        [this, files]() {
            emit this->openFilesRequested(files);
        },
        Qt::QueuedConnection
    );
}

#endif // Q_OS_WIN

} // namespace Mayo
