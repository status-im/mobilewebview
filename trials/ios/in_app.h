// The tests run inside exec(), as an app does. Qt gives main() a stack of its own on iOS, and the
// JavaScriptCore of iOS 18 ends a program that calls it from there.
#pragma once

#ifdef __cplusplus

#include <QtTest/QtTest>

#include <QGuiApplication>
#include <QTimer>

#undef QTEST_MAIN
#define QTEST_MAIN(TestObject) \
    int main(int argc, char *argv[]) \
    { \
        QGuiApplication app(argc, argv); \
        QTimer::singleShot(0, &app, [&]() { \
            TestObject test; \
            app.exit(QTest::qExec(&test, argc, argv)); \
        }); \
        return app.exec(); \
    }

#endif
