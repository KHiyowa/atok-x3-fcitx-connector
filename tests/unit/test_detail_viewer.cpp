#include "detail_model.h"
#include <QApplication>
#include <QTextBrowser>
#include <cassert>

class DenyBrowser final : public QTextBrowser {
public:
    using QTextBrowser::QTextBrowser;
    QVariant loadResource(int, const QUrl &) override { ++loads; return {}; }
    int loads=0;
};
int main(int argc,char **argv) {
    QApplication app(argc,argv);
    DenyBrowser browser; browser.setOpenLinks(false); browser.setOpenExternalLinks(false);
    browser.setHtml("<img src='file:///etc/passwd'><a href='https://invalid.example'>x</a>");
    assert(!browser.loadResource(0,QUrl("file:///etc/passwd")).isValid() && browser.loads==1);
    auto safe=atok::detail::renderMarkup("<EXT01>辞典</EXT01>");
    browser.setHtml(QString::fromStdString(safe.html));
    assert(browser.toPlainText().contains(QStringLiteral("辞典")));
    assert(safe.html.find("<EXT01>")==std::string::npos);
    return 0;
}
