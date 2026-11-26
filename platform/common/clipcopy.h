// Reads the text box the person is typing in by select-all + copy (Windows, macOS):
// put a one-off marker on the clipboard, send the keys, wait for the app to replace the marker,
// put the caret back at the end, then restore whatever was on the clipboard before.
#pragma once
#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>
#include <QRandomGenerator>
#include <QTimer>
#include <functional>
#include <memory>

namespace clipcopy {

inline QMimeData *clone(const QMimeData *src) {
    auto *m = new QMimeData;
    if (!src) return m;
    for (const QString &f : src->formats()) m->setData(f, src->data(f));
    return m;
}

// sendCopy: select all + copy in the app with focus. sendEnd: caret to the end of the text.
inline void capture(QObject *ctx, std::function<void()> sendCopy, std::function<void()> sendEnd,
                    std::function<void(QString)> done) {
    QClipboard *cb = QGuiApplication::clipboard();
    std::shared_ptr<QMimeData> saved(clone(cb->mimeData()));
    const QString marker = QStringLiteral("⁣emoji-popup-") + QString::number(QRandomGenerator::global()->generate64(), 16);
    cb->setText(marker);

    auto finish = [cb, saved, sendEnd, done](const QString &text) {
        if (!text.isEmpty()) sendEnd();
        if (!saved->formats().isEmpty()) cb->setMimeData(clone(saved.get()));
        done(text.right(500));
    };
    // Two tries: apps fill the clipboard within ~50 ms; an empty box must not stall the popup.
    auto attempt = std::make_shared<std::function<void(int)>>();
    *attempt = [ctx, cb, marker, sendCopy, finish, attempt](int n) {
        sendCopy();
        auto *t = new QTimer(ctx);
        auto tries = std::make_shared<int>(0);
        QObject::connect(t, &QTimer::timeout, ctx, [t, tries, n, cb, marker, finish, attempt] {
            const QString now = cb->text();
            const bool got = now != marker && !now.trimmed().isEmpty();
            if (!got && ++*tries < (n == 1 ? 8 : 10)) return;
            t->stop(); t->deleteLater();
            if (!got && n == 1) { QTimer::singleShot(80, [attempt] { (*attempt)(2); }); return; }
            finish(got ? now : QString());
            *attempt = nullptr;   // break the self-reference
        });
        t->start(40);
    };
    QTimer::singleShot(20, ctx, [attempt] { (*attempt)(1); });
}

}  // namespace clipcopy
