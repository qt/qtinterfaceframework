// Copyright (C) 2024 The Qt Company Ltd.
// SPDX-License-Identifier: LicenseRef-Qt-Commercial OR GPL-3.0-only

#include "rotestbase.h"
#include "echo.h"
#include "echozoned.h"

#include <QIfConfiguration>
#include <QIfServiceManager>
#include <QRemoteObjectDynamicReplica>
#include <QRemoteObjectNode>

using namespace Qt::StringLiterals;

void RoTestBase::testRemoteObjectsConfig()
{
    if (m_isSimulationBackend)
        QSKIP("This test is only for remoteobject");

    Echo client;
    QSignalSpy initSpy(&client, &QIfAbstractFeature::isInitializedChanged);
    QVERIFY(initSpy.isValid());
    QVERIFY(client.startAutoDiscovery() > QIfAbstractFeature::ErrorWhileLoading);

    EchoZoned zonedClient;
    QSignalSpy zonedInitSpy(&zonedClient, &QIfAbstractFeature::isInitializedChanged);
    QVERIFY(zonedInitSpy.isValid());
    zonedClient.setServiceObject(client.serviceObject());

    // Test with same URL for all services
    startServer({"--serverUrl", "local:myTestUrl"});
    client.serviceObject()->updateServiceSettings(QVariantMap({{QString("connectionUrl"), QVariant("local:myTestUrl")}}));

    //wait until the client has connected and initial values are set
    WAIT_AND_COMPARE(initSpy, 1);
    QVERIFY(client.isInitialized());

    WAIT_AND_COMPARE(zonedInitSpy, 1);
    QVERIFY(zonedClient.isInitialized());

    cleanupTestData();
    QVERIFY(!client.isInitialized());
    QVERIFY(!zonedClient.isInitialized());
    initSpy.clear();
    zonedInitSpy.clear();
    QVERIFY(client.startAutoDiscovery() > QIfAbstractFeature::ErrorWhileLoading);
    zonedClient.setServiceObject(client.serviceObject());

    // Test with conf file, which uses different URLs for different services
    startServer({"--serverConf", QFINDTESTDATA("server.conf")});
    client.serviceObject()->updateServiceSettings(QVariantMap({
        {QString("org.example.echomodule.EchoZoned"), QVariantMap({{QString("connectionUrl"), QVariant("local:echozoned")}})},
        {QString("org.example.echomodule"), QVariantMap({{QString("connectionUrl"), QVariant("local:echomoduleconf")}})}
    }));


    //wait until the client has connected and initial values are set
    WAIT_AND_COMPARE(initSpy, 1);
    QVERIFY(client.isInitialized());

    WAIT_AND_COMPARE(zonedInitSpy, 1);
    QVERIFY(zonedClient.isInitialized());
}

// A hand-written client can call fetchData() with any range. Make sure the server survives it.
void RoTestBase::testModelInvalidFetch()
{
    startServer({"--serverUrl", "local:myTestUrl"});

    QRemoteObjectNode node;
    QVERIFY(node.connectToNode(QUrl(u"local:myTestUrl"_s)));
    QScopedPointer<QRemoteObjectDynamicReplica> replica(
                node.acquireDynamic(u"org.example.echomodule.Echo.contactList"_s));
    QVERIFY(replica->waitForSource());

    QSignalSpy dataChangedSpy(replica.data(), SIGNAL(dataChanged(QUuid,QList<QVariant>,int,int)));
    QVERIFY(dataChangedSpy.isValid());
    QSignalSpy dataFetchedSpy(replica.data(), SIGNAL(dataFetched(QUuid,QList<QVariant>,int,bool)));
    QVERIFY(dataFetchedSpy.isValid());

    const QUuid identifier = QUuid::createUuid();
    auto fetchData = [&replica, identifier](int start, int count) {
        QVERIFY(QMetaObject::invokeMethod(replica.data(), "fetchData", Q_ARG(QUuid, identifier),
                                          Q_ARG(int, start), Q_ARG(int, count)));
    };
    QVERIFY(QMetaObject::invokeMethod(replica.data(), "registerInstance", Q_ARG(QUuid, identifier)));

    // Make sure the model has one row
    sendCmd("insert");
    WAIT_AND_COMPARE(dataChangedSpy, 1);

    fetchData(-1000, 1001);
    fetchData(-1, 2);
    fetchData(0, -1);

    // A range behind the end is valid, but empty
    fetchData(std::numeric_limits<int>::max(), std::numeric_limits<int>::max());
    fetchData(0, 10);
    QTRY_COMPARE(dataFetchedSpy.count(), 2);
    QCOMPARE(dataFetchedSpy.at(0).at(1).toList().count(), 0);
    QCOMPARE(dataFetchedSpy.at(1).at(2).toInt(), 0);
    QCOMPARE(dataFetchedSpy.at(1).at(1).toList().count(), 1);
#if QT_CONFIG(process)
    QCOMPARE(m_serverProcess->state(), QProcess::Running);
#endif
}
