// Construct two real Viewer instances on a private D-Bus session and verify
// the pane supplied at construction selects independent placement receivers.
#define ATOK_DETAIL_VIEWER_TESTING 1
#define main detail_viewer_program_main
#include "../../src/detail/viewer.cpp"
#undef main

#include <cassert>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    Viewer detail({}, {}, QStringLiteral("/usr/bin/ffplay"), QString());
    Viewer explain({}, {}, QStringLiteral("/usr/bin/ffplay"), QStringLiteral("explain"));
    detail.testStartPlacementReceiver();
    explain.testStartPlacementReceiver();
    assert(detail.testPlacementReceiverStarted());
    assert(explain.testPlacementReceiverStarted());
    return 0;
}
