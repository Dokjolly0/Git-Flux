#include <catch2/reporters/catch_reporter_event_listener.hpp>
#include <catch2/reporters/catch_reporter_registrars.hpp>

#include <QCoreApplication>

// The Qt application is created lazily by gf::tests::ensureQtApp(); destroy it once, at the end of the run.
namespace
{
    struct QtAppCleanupListener : Catch::EventListenerBase
    {
        using Catch::EventListenerBase::EventListenerBase;

        void testRunEnded(Catch::TestRunStats const&) override
        {
            delete QCoreApplication::instance();
        }
    };

    CATCH_REGISTER_LISTENER(QtAppCleanupListener)
} // namespace
