// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0

#include "backend/UpdateChecker.hpp"

#include "core/PackageFilter.hpp"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <string_view>

namespace fluctus::updater::backend {

namespace {

constexpr std::int64_t kSecurityCacheTtlSeconds = std::int64_t{6} * 3600;
constexpr int kProcessTimeoutMs = 45'000;

[[nodiscard]] std::unordered_set<std::string> splitNonEmptyLines(const QByteArray &bytes) {
    std::unordered_set<std::string> out;
    const std::string_view text(bytes.constData(), static_cast<std::size_t>(bytes.size()));
    std::size_t pos = 0;
    while (pos < text.size()) {
        std::size_t end = text.find('\n', pos);
        if (end == std::string_view::npos) {
            end = text.size();
        }
        std::string_view line = text.substr(pos, end - pos);
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) {
            line.remove_suffix(1);
        }
        if (!line.empty()) {
            out.emplace(line);
        }
        pos = end < text.size() ? end + 1 : text.size();
    }
    return out;
}

[[nodiscard]] QStringList desktopEntryPaths() {
    const QDir appsDir(QStringLiteral("/usr/share/applications"));
    if (!appsDir.exists()) {
        return {};
    }
    const QStringList files = appsDir.entryList({QStringLiteral("*.desktop")}, QDir::Files);
    QStringList fullPaths;
    fullPaths.reserve(files.size());
    for (const QString &file : files) {
        fullPaths.append(appsDir.filePath(file));
    }
    return fullPaths;
}

} // namespace

UpdateChecker::UpdateChecker(QObject *parent)
    : QObject(parent) {}

UpdateChecker::~UpdateChecker() {
    cancelActiveProcesses();
}

std::vector<core::SecurityAdvisory> UpdateChecker::parseSecurityTrackerJson(const QByteArray &json) {
    std::vector<core::SecurityAdvisory> out;
    QJsonParseError err{};
    const QJsonDocument doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isArray()) {
        return out;
    }

    const QJsonArray arr = doc.array();
    out.reserve(static_cast<std::size_t>(arr.size()));
    for (const auto &val : arr) {
        if (!val.isObject()) {
            continue;
        }
        const QJsonObject obj = val.toObject();
        const QString fixed = obj.value(QStringLiteral("fixed")).toString().trimmed();
        if (fixed.isEmpty()) {
            continue;
        }

        core::SecurityAdvisory adv;
        adv.name = obj.value(QStringLiteral("name")).toString().toStdString();
        adv.status = obj.value(QStringLiteral("status")).toString().toStdString();
        adv.severity = core::parseSeverity(obj.value(QStringLiteral("severity")).toString().toStdString());
        adv.affectedVersion = obj.value(QStringLiteral("affected")).toString().toStdString();
        adv.fixedVersion = fixed.toStdString();
        adv.type = obj.value(QStringLiteral("type")).toString().toStdString();

        const QJsonArray pkgArr = obj.value(QStringLiteral("packages")).toArray();
        for (const auto &pkgVal : pkgArr) {
            const QString pkg = pkgVal.toString().trimmed();
            if (!pkg.isEmpty()) {
                adv.packages.push_back(pkg.toStdString());
            }
        }
        const QJsonArray cveArr = obj.value(QStringLiteral("issues")).toArray();
        for (const auto &cveVal : cveArr) {
            const QString cve = cveVal.toString().trimmed();
            if (!cve.isEmpty()) {
                adv.cveIds.push_back(cve.toStdString());
            }
        }
        if (!adv.packages.empty()) {
            out.push_back(std::move(adv));
        }
    }
    return out;
}

void UpdateChecker::checkNow(bool checkAur, bool checkFlatpak, bool checkSecurity) {
    if (m_running) {
        return;
    }
    m_running = true;
    ++m_generation;
    m_remainingTasks = 0;

    m_pacmanPending.clear();
    m_aurPending.clear();
    m_flatpakPending.clear();
    m_explicitPackages.clear();
    m_desktopAppPackages.clear();

    Q_EMIT checkStarted();

    // Guard so premature synchronous completion doesn't finalize before all tasks are launched.
    ++m_remainingTasks;

    // 1. Pacman official repo updates (`checkupdates`)
    const QByteArray envCheckupdates = qgetenv("FLUCTUS_UPDATER_CHECKUPDATES_CMD");
    if (!envCheckupdates.isEmpty()) {
        spawnProcess(
            QStringLiteral("/bin/sh"),
            {QStringLiteral("-c"), QString::fromUtf8(envCheckupdates)},
            [this](const QByteArray &out, int /*exitCode*/) {
                m_pacmanPending = core::parseArchUpdateLines(
                    std::string_view(out.constData(), static_cast<std::size_t>(out.size())),
                    core::PackageSource::Pacman
                );
            }
        );
    } else if (!QStandardPaths::findExecutable(QStringLiteral("checkupdates")).isEmpty()) {
        spawnProcess(
            QStringLiteral("checkupdates"),
            {},
            [this](const QByteArray &out, int exitCode) {
                // checkupdates returns 0 (updates found) or 2 (no updates).
                if (exitCode == 0) {
                    m_pacmanPending = core::parseArchUpdateLines(
                        std::string_view(out.constData(), static_cast<std::size_t>(out.size())),
                        core::PackageSource::Pacman
                    );
                }
            }
        );
    }

    // 2. AUR updates (`paru -Qua`)
    if (checkAur) {
        const QByteArray envAur = qgetenv("FLUCTUS_UPDATER_AUR_CMD");
        if (!envAur.isEmpty()) {
            spawnProcess(
                QStringLiteral("/bin/sh"),
                {QStringLiteral("-c"), QString::fromUtf8(envAur)},
                [this](const QByteArray &out, int /*exitCode*/) {
                    m_aurPending = core::parseArchUpdateLines(
                        std::string_view(out.constData(), static_cast<std::size_t>(out.size())),
                        core::PackageSource::Aur
                    );
                }
            );
        } else if (!QStandardPaths::findExecutable(QStringLiteral("paru")).isEmpty()) {
            spawnProcess(
                QStringLiteral("paru"),
                {QStringLiteral("-Qua")},
                [this](const QByteArray &out, int exitCode) {
                    if (exitCode == 0) {
                        m_aurPending = core::parseArchUpdateLines(
                            std::string_view(out.constData(), static_cast<std::size_t>(out.size())),
                            core::PackageSource::Aur
                        );
                    }
                }
            );
        }
    }

    // 3. Flatpak app updates (both system and user installations)
    if (checkFlatpak) {
        const QByteArray envFlatpak = qgetenv("FLUCTUS_UPDATER_FLATPAK_CMD");
        if (!envFlatpak.isEmpty()) {
            spawnProcess(
                QStringLiteral("/bin/sh"),
                {QStringLiteral("-c"), QString::fromUtf8(envFlatpak)},
                [this](const QByteArray &out, int /*exitCode*/) {
                    m_flatpakPending = core::parseFlatpakUpdateLines(
                        std::string_view(out.constData(), static_cast<std::size_t>(out.size()))
                    );
                }
            );
        } else if (!QStandardPaths::findExecutable(QStringLiteral("flatpak")).isEmpty()) {
            const QStringList commonArgs = {
                QStringLiteral("remote-ls"),
                QStringLiteral("--updates"),
                QStringLiteral("--app"),
                QStringLiteral("--columns=application,version,branch"),
            };
            auto appendFlatpak = [this](const QByteArray &out, int exitCode) {
                if (exitCode != 0) {
                    return;
                }
                auto parsed = core::parseFlatpakUpdateLines(
                    std::string_view(out.constData(), static_cast<std::size_t>(out.size()))
                );
                for (auto &pkg : parsed) {
                    const bool exists = std::ranges::any_of(m_flatpakPending, [&pkg](const core::PendingPackage &p) {
                        return p.name == pkg.name && p.newVersion == pkg.newVersion;
                    });
                    if (!exists) {
                        m_flatpakPending.push_back(std::move(pkg));
                    }
                }
            };

            QStringList sysArgs = commonArgs;
            sysArgs.append(QStringLiteral("--system"));
            spawnProcess(QStringLiteral("flatpak"), sysArgs, appendFlatpak);

            QStringList userArgs = commonArgs;
            userArgs.append(QStringLiteral("--user"));
            spawnProcess(QStringLiteral("flatpak"), userArgs, appendFlatpak);
        }
    }

    // 4. Local pacman metadata (explicit packages + .desktop app owners)
    if (!QStandardPaths::findExecutable(QStringLiteral("pacman")).isEmpty()) {
        spawnProcess(
            QStringLiteral("pacman"),
            {QStringLiteral("-Qeq")},
            [this](const QByteArray &out, int exitCode) {
                if (exitCode == 0) {
                    m_explicitPackages = splitNonEmptyLines(out);
                }
            }
        );

        const QStringList desktopFiles = desktopEntryPaths();
        if (!desktopFiles.isEmpty()) {
            QStringList args;
            args.reserve(desktopFiles.size() + 1);
            args.append(QStringLiteral("-Qoq"));
            args.append(desktopFiles);
            spawnProcess(
                QStringLiteral("pacman"),
                args,
                [this](const QByteArray &out, int /*exitCode*/) {
                    // pacman -Qoq returns 1 if any single desktop file is unowned (e.g. flatpak/local),
                    // while still printing all owned package names to stdout.
                    m_desktopAppPackages = splitNonEmptyLines(out);
                }
            );
        }
    }

    // 5. Arch Security Tracker JSON (cached 6h)
    if (checkSecurity) {
        fetchSecurityTrackerIfNeeded();
    }

    // Release the launcher guard.
    finishOneTask();
}

void UpdateChecker::spawnProcess(
    const QString &program,
    const QStringList &args,
    std::function<void(const QByteArray &stdoutData, int exitCode)> onDone
) {
    ++m_remainingTasks;
    const std::uint64_t gen = m_generation;

    auto *proc = new QProcess(this);
    m_activeProcesses.emplace_back(proc);

    auto *timeout = new QTimer(proc);
    timeout->setSingleShot(true);
    timeout->setInterval(kProcessTimeoutMs);
    connect(timeout, &QTimer::timeout, proc, [proc]() {
        if (proc->state() != QProcess::NotRunning) {
            proc->kill();
        }
    });

    auto completed = std::make_shared<bool>(false);
    auto finish = [this, proc, gen, onDone = std::move(onDone), completed](int exitCode) {
        if (*completed) {
            return;
        }
        *completed = true;
        const QByteArray out = proc->readAllStandardOutput();
        proc->deleteLater();
        if (gen != m_generation) {
            return;
        }
        onDone(out, exitCode);
        finishOneTask();
    };

    connect(proc, &QProcess::finished, this, [finish](int exitCode, QProcess::ExitStatus /*status*/) {
        finish(exitCode);
    });
    connect(proc, &QProcess::errorOccurred, this, [finish](QProcess::ProcessError /*err*/) {
        finish(-1);
    });

    timeout->start();
    proc->start(program, args);
}

void UpdateChecker::fetchSecurityTrackerIfNeeded() {
    const QByteArray envUrl = qgetenv("FLUCTUS_UPDATER_SECURITY_URL");
    if (envUrl == "disabled" || envUrl == "none") {
        return;
    }

    const std::int64_t now = QDateTime::currentSecsSinceEpoch();
    if (!m_cachedAdvisories.empty() && (now - m_advisoriesFetchedUtc) < kSecurityCacheTtlSeconds) {
        return;
    }

    const QUrl url = envUrl.isEmpty()
        ? QUrl(QStringLiteral("https://security.archlinux.org/json"))
        : QUrl(QString::fromUtf8(envUrl));

    if (url.isLocalFile()) {
        QFile file(url.toLocalFile());
        if (file.open(QIODevice::ReadOnly)) {
            m_cachedAdvisories = parseSecurityTrackerJson(file.readAll());
            m_advisoriesFetchedUtc = now;
        }
        return;
    }

    ++m_remainingTasks;
    const std::uint64_t gen = m_generation;
    QNetworkRequest req(url);
    req.setTransferTimeout(12'000);
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("FluctusUpdater/0.2"));

    QNetworkReply *reply = m_nam.get(req);
    connect(reply, &QNetworkReply::finished, this, [this, reply, gen]() {
        const QByteArray payload = reply->error() == QNetworkReply::NoError ? reply->readAll() : QByteArray();
        reply->deleteLater();
        if (gen != m_generation) {
            return;
        }
        if (!payload.isEmpty()) {
            auto parsed = parseSecurityTrackerJson(payload);
            if (!parsed.empty()) {
                m_cachedAdvisories = std::move(parsed);
                m_advisoriesFetchedUtc = QDateTime::currentSecsSinceEpoch();
            }
        }
        finishOneTask();
    });
}

void UpdateChecker::finishOneTask() {
    if (m_remainingTasks > 0) {
        --m_remainingTasks;
    }
    if (m_remainingTasks == 0 && m_running) {
        finalizePass();
    }
}

void UpdateChecker::finalizePass() {
    m_running = false;
    m_activeProcesses.clear();

    std::vector<core::PendingPackage> combined;
    combined.reserve(m_pacmanPending.size() + m_aurPending.size() + m_flatpakPending.size());
    combined.insert(combined.end(), m_pacmanPending.begin(), m_pacmanPending.end());
    combined.insert(combined.end(), m_aurPending.begin(), m_aurPending.end());
    combined.insert(combined.end(), m_flatpakPending.begin(), m_flatpakPending.end());

    core::enrichPendingPackages(combined, m_explicitPackages, m_desktopAppPackages);
    const core::FilterResult result = core::filterAndRankUpdates(std::move(combined), m_cachedAdvisories);
    Q_EMIT checkFinished(result);
}

void UpdateChecker::cancelActiveProcesses() {
    ++m_generation;
    m_running = false;
    for (const QPointer<QProcess> &proc : m_activeProcesses) {
        if (proc && proc->state() != QProcess::NotRunning) {
            proc->kill();
            proc->waitForFinished(500);
        }
    }
    m_activeProcesses.clear();
}

} // namespace fluctus::updater::backend
