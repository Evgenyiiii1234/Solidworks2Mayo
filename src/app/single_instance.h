/****************************************************************************
** Copyright (c) 2016, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#pragma once

#include <QtCore/QObject>
#include <QtCore/QString>
#include <QtCore/QStringList>

#include <atomic>
#include <thread>

namespace Mayo {

// Zero-dependency single-instance guard & file-open IPC (pure Win32 on Windows, no-op stub elsewhere).
// Uses a per-session named mutex and named pipe so secondary launches forward file arguments
// (or a window-activation wake-up token) to the primary instance without requiring Qt5Network.
class SingleInstanceGuard : public QObject {
    Q_OBJECT
public:
    explicit SingleInstanceGuard(const QString& uniqueKey, QObject* parent = nullptr);
    ~SingleInstanceGuard() override;

    SingleInstanceGuard(const SingleInstanceGuard&) = delete;
    SingleInstanceGuard& operator=(const SingleInstanceGuard&) = delete;

    // Attempts to become the primary instance.
    // Returns true if this process owns the mutex (and starts the IPC listener).
    // Returns false if another primary instance is already running.
    bool tryAcquirePrimary();

    bool isPrimary() const { return m_isPrimary; }

    // Sends filePaths to an already-running primary instance over the IPC pipe.
    // Even if filePaths is empty, sends a wake-up token so the primary restores its window.
    bool sendOpenFilesToPrimary(const QStringList& filePaths, int timeoutMs = 2000) const;

signals:
    void openFilesRequested(const QStringList& filePaths);

private:
#ifdef Q_OS_WIN
    void pipeServerLoop(void* initialPipeHandle);
    void dispatchPayload(const QByteArray& payload);
#endif

    QString m_uniqueKey;
    bool m_isPrimary = false;
    std::atomic<bool> m_stopRequested{ false };
#ifdef Q_OS_WIN
    void* m_mutexHandle = nullptr;
    void* m_stopEvent = nullptr;
    std::thread m_listenerThread;
#endif
};

} // namespace Mayo
