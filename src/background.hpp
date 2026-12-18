#pragma once
#include <QFutureWatcher>
#include <QPromise>
#include <QThreadPool>
#include <type_traits>

namespace lens {
// Short reads can outlive a picker or settings dialog. The worker only owns
// its input. The watcher owns all widget references and dies with the dialog.
// Keep the pools bounded across repeated opens, with independent queues for
// storage and host package queries.
enum class ReadQueue { Storage, Package };
template<ReadQueue queue>
QThreadPool &readPool() {
    static QThreadPool pool;
    pool.setMaxThreadCount(2);
    return pool;
}

template<ReadQueue queue,typename Work,typename Apply>
void readAsync(QObject *owner,Work work,Apply apply) {
    using Result=std::invoke_result_t<Work>;
    QPromise<Result> promise;
    auto watcher=new QFutureWatcher<Result>(owner);
    QObject::connect(watcher,&QFutureWatcher<Result>::finished,watcher,[watcher,apply=std::move(apply)]() mutable {
        watcher->deleteLater();
        if (!watcher->isCanceled()) apply(watcher->future().takeResult());
    });
    QObject::connect(watcher,&QObject::destroyed,[future=promise.future()]() mutable {future.cancel();});
    watcher->setFuture(promise.future());
    readPool<queue>().start([promise=std::move(promise),work=std::move(work)]() mutable {
        promise.start();
        if (!promise.isCanceled()) promise.addResult(work());
        promise.finish();
    });
}
}
