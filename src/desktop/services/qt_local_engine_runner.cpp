#include "desktop/services/qt_local_engine_runner.hpp"

#include "core/modules/ai/bl/local_engine_protocol.hpp"
#include "desktop/services/qt_path.hpp"

#include <QElapsedTimer>
#include <QProcess>
#include <QProcessEnvironment>

namespace gf::desktop::services
{
    namespace
    {
        using ai::bo::LocalEngineEvent;
        using ai::bo::ProviderError;
        using Kind = ProviderError::Kind;

        constexpr qint64 kMaxOutputBytes = 4 * 1024 * 1024;

        std::unexpected<ProviderError> fail(const Kind kind, std::string detail = {})
        {
            return std::unexpected(ProviderError{.kind = kind, .httpStatus = 0, .detail = std::move(detail)});
        }

        /// The worker's error codes (LocalEngineEvent::code) as provider errors.
        ProviderError fromWorker(const LocalEngineEvent& event)
        {
            if (event.code == "too_long") return {.kind = Kind::BadRequest, .httpStatus = 0, .detail = "context"};
            if (event.code == "model_load") return {.kind = Kind::NotConfigured, .httpStatus = 0, .detail = "local model"};
            // "Always the GPU" without a GPU, or without the memory for the model (task 7.9)
            if (event.code == "gpu") return {.kind = Kind::NotConfigured, .httpStatus = 0, .detail = "gpu"};
            if (event.code == "bad_request" || event.code == "grammar")
            {
                return {.kind = Kind::BadRequest, .httpStatus = 0, .detail = "local request"};
            }
            return {.kind = Kind::ServerError, .httpStatus = 0, .detail = "local engine"};
        }

        QProcessEnvironment minimalEnvironment()
        {
            QProcessEnvironment environment;
#ifdef _WIN32
            // Windows needs these to load system libraries; nothing of the user's environment otherwise
            const auto system = QProcessEnvironment::systemEnvironment();
            for (const auto* name : {"SystemRoot", "windir"})
            {
                if (system.contains(QString::fromLatin1(name)))
                    environment.insert(QString::fromLatin1(name), system.value(QString::fromLatin1(name)));
            }
#endif
            return environment;
        }

        void stopProcess(QProcess& process)
        {
            if (process.state() == QProcess::NotRunning) return;
            process.kill();
            process.waitForFinished(5000);
        }
    } // namespace

    std::expected<LocalEngineEvent, ProviderError> QtLocalEngineRunner::run(const ai::ports::LocalEngineRun& run,
                                                                           const ai::ports::LocalEngineProgress& onProgress,
                                                                           const std::stop_token stop)
    {
        if (stop.stop_requested()) return fail(Kind::Cancelled);

        QProcess process;
        process.setProgram(pathToQString(run.worker));
        process.setArguments({});
        process.setWorkingDirectory(pathToQString(run.worker.parent_path()));
        process.setProcessEnvironment(minimalEnvironment());
        process.setProcessChannelMode(QProcess::SeparateChannels);
        process.setStandardErrorFile(QProcess::nullDevice());
        process.start(QIODevice::ReadWrite);
        if (!process.waitForStarted(10000)) return fail(Kind::NotConfigured, "local worker");

        const std::string request = ai::bl::LocalEngineProtocol::encodeRequest(run.request);
        process.write(request.data(), static_cast<qint64>(request.size()));
        process.closeWriteChannel();

        QElapsedTimer clock;
        clock.start();
        qint64 readBytes = 0;
        std::optional<LocalEngineEvent> last;
        while (true)
        {
            if (stop.stop_requested())
            {
                stopProcess(process);
                return fail(Kind::Cancelled);
            }
            if (clock.elapsed() > run.timeout.count())
            {
                stopProcess(process);
                return fail(Kind::Timeout, "local timeout");
            }
            const bool running = process.state() != QProcess::NotRunning;
            if (running) process.waitForReadyRead(50);
            while (process.canReadLine() || (!running && process.bytesAvailable() > 0))
            {
                const QByteArray line = process.readLine(kMaxOutputBytes);
                readBytes += line.size();
                if (readBytes > kMaxOutputBytes)
                {
                    stopProcess(process);
                    return fail(Kind::MalformedResponse, "local engine");
                }
                if (line.trimmed().isEmpty()) continue;
                auto event = ai::bl::LocalEngineProtocol::decodeEvent(line.toStdString());
                if (!event)
                {
                    stopProcess(process);
                    return fail(Kind::MalformedResponse, "local engine");
                }
                if (event->kind == LocalEngineEvent::Kind::Done || event->kind == LocalEngineEvent::Kind::Error
                    || event->kind == LocalEngineEvent::Kind::Probe)
                {
                    last = std::move(*event);
                    break;
                }
                if (onProgress) onProgress(*event);
            }
            if (last) break;
            if (!running && process.bytesAvailable() == 0) break;
        }
        // The last event is out: the worker exits on its own, otherwise it is stopped
        if (!process.waitForFinished(5000)) stopProcess(process);

        if (!last) return fail(Kind::ServerError, "local engine stopped");
        if (last->kind == LocalEngineEvent::Kind::Error) return std::unexpected(fromWorker(*last));
        return *last;
    }
} // namespace gf::desktop::services
