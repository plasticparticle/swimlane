#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QQuickWindow>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>
#include <QSignalSpy>

#include "assistant.h"
#include "bpmnio.h"
#include "canvas.h"
#include "document.h"
#include "layout.h"
#include "docs.h"
#include "history.h"
#include "otherio.h"
#include "ops.h"
#include "project.h"
#include "renderer.h"
#include "theme.h"
#include "translator.h"

namespace {

// A process without any drawing: lanes, a decision, a loop back, a note,
// and an attribute the modeler does not know.
QByteArray fixture() {
    QFile file(QString(SRCDIR) + "/fixtures/leave.bpmn");
    if (!file.open(QIODevice::ReadOnly))
        qFatal("fixture missing");
    return file.readAll();
}
const QByteArray kBare = fixture();


Diagram bare() {
    Diagram d;
    QString error;
    if (!BpmnIO::load(kBare, d, &error))
        qFatal("%s", qPrintable(error));
    Layout::finishImport(d);
    return d;
}

}

class SwimlaneTests : public QObject {
    Q_OBJECT

private slots:
    void initTestCase()
    {
        // Keeps version copies and settings out of the user's own folders.
        QStandardPaths::setTestModeEnabled(true);
    }

    void readsAProcessWithoutADrawing()
    {
        Diagram d;
        QString error;
        QVERIFY2(BpmnIO::load(kBare, d, &error), qPrintable(error));
        QCOMPARE(d.name, QString("Leave request"));
        QVERIFY(d.meta.value("needsLayout").toBool());
        QCOMPARE(d.node("Fill")->parent, QString("L1"));
        QCOMPARE(d.node("Decide")->parent, QString("L2"));
        QCOMPARE(d.node("End")->props.value("eventDefinition").toString(), QString("terminate"));
        QCOMPARE(d.node("Note")->name, QString("Only for full days"));
        QVERIFY(d.edge("F4")->props.value("default").toBool());
        QVERIFY(d.edge("F3")->props.value("conditional").toBool());
    }

    void rejectsWhatIsNotBpmn()
    {
        Diagram d;
        QString error;
        QVERIFY(!BpmnIO::load("<html/>", d, &error));
        QVERIFY(!error.isEmpty());
        QVERIFY(!BpmnIO::load("not xml at all <", d, &error));
    }

    void layoutPlacesEverythingWithoutOverlap()
    {
        const Diagram d = bare();
        for (const auto &n : d.nodes)
            QVERIFY2(n.rect.width() > 0 && n.rect.height() > 0, qPrintable(n.id));
        for (const auto &a : d.nodes)
            for (const auto &b : d.nodes)
                if (a.id < b.id && !Types::isContainer(a.type) && !Types::isContainer(b.type))
                    QVERIFY2(!a.rect.intersects(b.rect), qPrintable(a.id + " overlaps " + b.id));
        // Each step lies inside its lane, and the flow runs left to right.
        QVERIFY(d.node("L1")->rect.contains(d.node("Fill")->rect));
        QVERIFY(d.node("L2")->rect.contains(d.node("Ok")->rect));
        QVERIFY(d.node("Start")->rect.right() < d.node("Fill")->rect.left());
        QVERIFY(d.node("Fill")->rect.right() < d.node("Decide")->rect.left());
        QVERIFY(d.node("L1")->rect.bottom() <= d.node("L2")->rect.top() + 0.5);
        for (const auto &e : d.edges)
            QVERIFY2(e.points.size() >= 2, qPrintable(e.id));
        // Flows bend only at right angles.
        for (const auto &e : d.edges) {
            if (e.type != "bpmn:sequenceFlow") continue;
            for (int i = 0; i + 1 < e.points.size(); ++i)
                QVERIFY2(qAbs(e.points[i].x() - e.points[i + 1].x()) < 0.5 || qAbs(e.points[i].y() - e.points[i + 1].y()) < 0.5,
                         qPrintable(e.id));
        }
    }

    void roundTripKeepsWhatItDoesNotUnderstand()
    {
        const Diagram d = bare();
        QString error;
        const QByteArray xml = BpmnIO::save(d, &error);
        QVERIFY2(!xml.isEmpty(), qPrintable(error));
        QVERIFY(xml.contains("acme:form=\"leave-1\""));
        QVERIFY(xml.contains("<acme:hint>keep me</acme:hint>"));
        QVERIFY(xml.contains("${ok}"));
        QVERIFY(xml.contains("default=\"F4\""));
        QVERIFY(xml.contains("terminateEventDefinition"));
        QVERIFY(xml.contains("BPMNShape"));

        Diagram again;
        QVERIFY2(BpmnIO::load(xml, again, &error), qPrintable(error));
        QVERIFY(!again.meta.value("needsLayout").toBool());
        QCOMPARE(again.nodes.size(), d.nodes.size());
        QCOMPARE(again.edges.size(), d.edges.size());
        QCOMPARE(again.node("Fill")->rect, d.node("Fill")->rect);
        QCOMPARE(again.node("Fill")->parent, QString("L1"));
        QCOMPARE(again.edge("F4")->points.size(), d.edge("F4")->points.size());
    }

    void changedEventTypeIsWrittenOut()
    {
        Diagram d = bare();
        d.node("End")->props["eventDefinition"] = "message";
        const QByteArray xml = BpmnIO::save(d, nullptr);
        QVERIFY(xml.contains("messageEventDefinition"));
        QVERIFY(!xml.contains("terminateEventDefinition"));
    }

    void pooledProcessBecomesACollaboration()
    {
        Diagram d;
        const auto ops = QJsonDocument::fromJson(R"([
            {"op":"add","id":"A","type":"bpmn:participant","name":"Shop"},
            {"op":"add","id":"B","type":"bpmn:participant","name":"Customer"},
            {"op":"add","id":"T1","type":"bpmn:sendTask","name":"Send offer","parent":"A"},
            {"op":"add","id":"T2","type":"bpmn:receiveTask","name":"Read offer","parent":"B"},
            {"op":"connect","from":"T1","to":"T2"},
            {"op":"layout"}])").array();
        const Ops::Result result = Ops::apply(d, ops);
        QVERIFY2(result.errors.isEmpty(), qPrintable(result.errors.join("; ")));
        QCOMPARE(d.edges.first().type, QString("bpmn:messageFlow"));
        QVERIFY(d.node("A")->rect.bottom() < d.node("B")->rect.top());

        const QByteArray xml = BpmnIO::save(d, nullptr);
        QVERIFY(xml.contains("<bpmn:collaboration"));
        QVERIFY(xml.contains("<bpmn:messageFlow"));
        Diagram again;
        QVERIFY(BpmnIO::load(xml, again, nullptr));
        QCOMPARE(again.node("T2")->parent, QString("B"));
    }

    void operationsEditAndReportMistakes()
    {
        Diagram d = bare();
        const auto ops = QJsonDocument::fromJson(R"([
            {"op":"add","id":"Tell","type":"bpmn:sendTask","name":"Tell the team","parent":"L2"},
            {"op":"connect","from":"Ok","to":"Tell"},
            {"op":"rename","id":"Ok","name":"Book it"},
            {"op":"delete","id":"Note"},
            {"op":"connect","from":"Nowhere","to":"Tell"},
            {"op":"add","type":"bpmn:unicorn"}])").array();
        const Ops::Result result = Ops::apply(d, ops);
        QCOMPARE(result.applied, 4);
        QCOMPARE(result.errors.size(), 2);
        QCOMPARE(d.node("Ok")->name, QString("Book it"));
        QVERIFY(!d.node("Note"));
        QVERIFY(!d.edge("A1"));
        // The new task was fitted in beside the one it follows.
        QVERIFY(d.node("Tell")->rect.left() > d.node("Ok")->rect.right());
        for (const auto &n : d.nodes)
            if (n.id != "Tell" && !Types::isContainer(n.type))
                QVERIFY2(!n.rect.intersects(d.node("Tell")->rect), qPrintable(n.id));
    }

    void checkFindsLooseEnds()
    {
        Diagram d = bare();
        QCOMPARE(Ops::check(d).size(), 0);
        d.removeEdge("F5");
        const QJsonArray issues = Ops::check(d);
        QCOMPARE(issues.size(), 2);
        QVERIFY(issues.first().toObject().value("message").toString().contains("Book the leave"));
    }

    void otherNotationsNeedTheirOwnFormat()
    {
        QTemporaryDir dir;
        Diagram d;
        Ops::apply(d, QJsonDocument::fromJson(R"([
            {"op":"add","id":"E1","type":"epc:event","name":"Order in"},
            {"op":"add","id":"F1","type":"epc:function","name":"Check order"},
            {"op":"connect","from":"E1","to":"F1"}])").array());
        QCOMPARE(d.edges.first().type, QString("flow:line"));
        QString error;
        QVERIFY(!Files::save(dir.filePath("x.bpmn"), d, &error));
        QVERIFY(!error.isEmpty());
        QVERIFY2(Files::save(dir.filePath("x.swim"), d, &error), qPrintable(error));
        Diagram again;
        QVERIFY(Files::load(dir.filePath("x.swim"), again, &error));
        QCOMPARE(again.nodes.size(), 2);
        QCOMPARE(again.node("F1")->rect, d.node("F1")->rect);
    }

    void exportsEveryFormat()
    {
        QTemporaryDir dir;
        const Diagram d = bare();
        QString error;
        for (const QString &suffix : {QString("svg"), QString("pdf"), QString("png")}) {
            const QString path = dir.filePath("out." + suffix);
            QVERIFY2(Render::exportFile(d, path, false, QColor("#FFD60A"), &error), qPrintable(error));
            QVERIFY(QFileInfo(path).size() > 500);
            QVERIFY(!QFileInfo::exists(path + ".part"));
        }
        QFile svg(dir.filePath("out.svg"));
        QVERIFY(svg.open(QIODevice::ReadOnly));
        QVERIFY(svg.readAll().contains("<path"));
        QVERIFY(!Render::exportFile(d, dir.filePath("out.gif"), false, QColor("#FFD60A"), &error));
        QVERIFY(!Render::exportFile(Diagram(), dir.filePath("empty.svg"), false, QColor("#FFD60A"), &error));
    }

    void documentUndoesAndNeverTouchesTheOriginal()
    {
        QTemporaryDir dir;
        const QString path = dir.filePath("leave.bpmn");
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(kBare);
        file.close();

        Document doc;
        QVERIFY(doc.open(path));
        QVERIFY(!doc.dirty());
        QVERIFY(!doc.canUndo());
        doc.rename("Ok", "Book it");
        QVERIFY(doc.dirty());
        const QString added = doc.appendNode("Ok", "bpmn:task");
        QVERIFY(!added.isEmpty());
        QCOMPARE(doc.diagram().node(added)->parent, QString("L2"));
        doc.undo();
        QVERIFY(!doc.diagram().node(added));
        doc.undo();
        QCOMPARE(doc.diagram().node("Ok")->name, QString("Book the leave"));
        doc.redo();
        QCOMPARE(doc.diagram().node("Ok")->name, QString("Book it"));

        // Opening and editing leaves the file as it was until Save.
        QVERIFY(file.open(QIODevice::ReadOnly));
        QCOMPARE(file.readAll(), kBare);
        file.close();
        QVERIFY(doc.saveAs(dir.filePath("copy.bpmn")));
        QVERIFY(!doc.dirty());
        QVERIFY(!doc.open(dir.filePath("missing.bpmn")));
        QVERIFY(!doc.message().isEmpty());
    }

    void movingANodeIntoAnotherLaneReparentsIt()
    {
        Document doc;
        QTemporaryDir dir;
        QFile file(dir.filePath("leave.bpmn"));
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(kBare);
        file.close();
        QVERIFY(doc.open(file.fileName()));
        const double dy = doc.diagram().node("L2")->rect.center().y() - doc.diagram().node("Start")->rect.center().y();
        doc.setSelection({"Start"});
        doc.beginMove();
        doc.moveBy(QPointF(0, dy));
        doc.endMove();
        QCOMPARE(doc.diagram().node("Start")->parent, QString("L2"));
        QVERIFY(doc.diagram().edge("F1")->points.size() >= 2);
        doc.undo();
        QCOMPARE(doc.diagram().node("Start")->parent, QString("L1"));
    }

    void canvasSelectsAndDragsWithTheMouse()
    {
        Document doc;
        const QString id = doc.addNode("bpmn:task", 200, 200);
        doc.addNode("bpmn:endEvent", 500, 200);
        QQuickWindow window;
        window.resize(800, 600);
        Canvas canvas(window.contentItem());
        canvas.setSize(QSizeF(800, 600));
        canvas.setDocument(&doc);
        window.show();
        QVERIFY(QTest::qWaitForWindowExposed(&window));
        doc.clearSelection();

        const QRectF before = doc.diagram().node(id)->rect;
        const QPoint at = canvas.itemRect(id).center().toPoint();
        QTest::mousePress(&window, Qt::LeftButton, Qt::NoModifier, at);
        QCOMPARE(doc.selection(), QStringList{id});
        QTest::mouseMove(&window, at + QPoint(30, 0));
        QTest::mouseMove(&window, at + QPoint(60, 40));
        QTest::mouseRelease(&window, Qt::LeftButton, Qt::NoModifier, at + QPoint(60, 40));
        const QRectF after = doc.diagram().node(id)->rect;
        QVERIFY(after.x() > before.x() && after.y() > before.y());
        // Moves land on the 10 px grid.
        QCOMPARE(std::fmod(after.x() - before.x(), 10.0), 0.0);
        QVERIFY(doc.canUndo());

        // A click on empty space clears the selection.
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, QPoint(5, 5));
        QVERIFY(doc.selection().isEmpty());

        // Connecting: pick the source, then click the target.
        doc.select(id);
        canvas.startConnect();
        QVERIFY(canvas.connecting());
        const int flows = doc.diagram().edges.size();
        const QString other = doc.diagram().nodes.last().id;
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, canvas.itemRect(other).center().toPoint());
        QCOMPARE(doc.diagram().edges.size(), flows + 1);
        QCOMPARE(doc.diagram().edges.last().type, QString("bpmn:sequenceFlow"));
        QVERIFY(!canvas.connecting());
    }

    void unrelatedFlowsNeverShareALine()
    {
        // Two pools that talk to each other a lot: the hard case for routing.
        Diagram d;
        QJsonArray ops;
        auto add = [&](const QJsonObject &o) { ops.append(o); };
        add({{"op", "add"}, {"id", "A"}, {"type", "bpmn:participant"}, {"name", "Shop"}});
        add({{"op", "add"}, {"id", "B"}, {"type", "bpmn:participant"}, {"name", "Bank"}});
        for (const QString &pool : {QString("A"), QString("B")})
            for (int i = 0; i < 6; ++i) {
                add({{"op", "add"}, {"id", pool + QString::number(i)}, {"type", i == 3 ? "bpmn:exclusiveGateway" : "bpmn:task"},
                     {"name", "Step"}, {"parent", pool}});
                if (i > 0) add({{"op", "connect"}, {"from", pool + QString::number(i - 1)}, {"to", pool + QString::number(i)}});
            }
        add({{"op", "connect"}, {"from", "A3"}, {"to", "A1"}});
        add({{"op", "connect"}, {"from", "A3"}, {"to", "A5"}});
        add({{"op", "connect"}, {"from", "B3"}, {"to", "B0"}});
        add({{"op", "connect"}, {"from", "A0"}, {"to", "B2"}});
        add({{"op", "connect"}, {"from", "B2"}, {"to", "A1"}});
        add({{"op", "connect"}, {"from", "A2"}, {"to", "B4"}});
        add({{"op", "connect"}, {"from", "B4"}, {"to", "A2"}});
        add({{"op", "connect"}, {"from", "A4"}, {"to", "B5"}});
        add({{"op", "connect"}, {"from", "B5"}, {"to", "A5"}});
        add({{"op", "layout"}});
        QVERIFY(Ops::apply(d, ops).errors.isEmpty());
        QCOMPARE(sharedLines(d), QStringList());
        QCOMPARE(flowsThroughShapes(d), QStringList());
        QCOMPARE(flowsAlongBorders(d), QStringList());
        QCOMPARE(flowsAlongBorders(bare()), QStringList());
        QCOMPARE(sharedLines(bare()), QStringList());
        QCOMPARE(flowsThroughShapes(bare()), QStringList());

        // Moving a shape re-routes its flows, and they stay apart.
        Document doc;
        doc.applyOps(ops, nullptr);
        doc.setSelection({"A2"});
        doc.beginMove();
        doc.moveBy(QPointF(40, 30));
        doc.endMove();
        QCOMPARE(sharedLines(doc.diagram()), QStringList());
    }

    void aFlowEndCanBeDockedByHand()
    {
        Document doc;
        const QString a = doc.addNode("bpmn:task", 200, 200), b = doc.addNode("bpmn:task", 500, 200);
        const QString flow = doc.connectNodes(a, b);
        const Edge *e = doc.diagram().edge(flow);
        const QRectF target = doc.diagram().node(b)->rect;
        // Left to its own devices it takes the facing connection points.
        QCOMPARE(e->points.first(), QPointF(doc.diagram().node(a)->rect.right(), 200));
        QCOMPARE(e->points.last(), QPointF(target.left(), 200));
        QCOMPARE(e->points.size(), 2);

        // Dragged above the target, the end snaps to the top connection
        // point and the flow bends around to reach it from above.
        doc.beginEdgeEnd(flow, false);
        doc.dragEdgeEnd(QPointF(target.center().x() + 4, target.top() - 30), b, 12);
        doc.endEdgeEnd();
        e = doc.diagram().edge(flow);
        QCOMPARE(e->props.value("targetSide").toString(), QString("top"));
        QCOMPARE(e->points.last(), QPointF(target.center().x(), target.top()));
        QVERIFY(e->points.size() >= 3);
        QVERIFY(e->points[e->points.size() - 2].y() < target.top());
        QCOMPARE(flowsThroughShapes(doc.diagram()), QStringList());

        // Away from the middle it stays where it was dropped, on the edge.
        doc.beginEdgeEnd(flow, false);
        doc.dragEdgeEnd(QPointF(target.left() + 30, target.top() - 10), b, 12);
        doc.endEdgeEnd();
        e = doc.diagram().edge(flow);
        QCOMPARE(e->points.last(), QPointF(target.left() + 30, target.top()));

        // It follows the shape, survives saving, and can be handed back.
        doc.setSelection({b});
        doc.beginMove();
        doc.moveBy(QPointF(0, 100));
        doc.endMove();
        e = doc.diagram().edge(flow);
        QCOMPARE(e->points.last(), QPointF(target.left() + 30, target.top() + 100));
        Diagram again;
        QVERIFY(BpmnIO::load(BpmnIO::save(doc.diagram(), nullptr), again, nullptr));
        QCOMPARE(again.edge(flow)->props.value("targetSide").toString(), QString("top"));
        QCOMPARE(again.edge(flow)->props.value("targetAt").toDouble(), 0.25);
        doc.resetRoute(flow);
        QVERIFY(!doc.diagram().edge(flow)->props.contains("targetSide"));

        // Dropped on another shape, the flow now leads there.
        const QString c = doc.addNode("bpmn:endEvent", 500, 500);
        doc.beginEdgeEnd(flow, false);
        doc.dragEdgeEnd(doc.diagram().node(c)->rect.center() - QPointF(30, 0), c, 12);
        doc.endEdgeEnd();
        QCOMPARE(doc.diagram().edge(flow)->target, c);
    }

    void badlyDrawnFlowsAreRepairedOnOpening()
    {
        // A file whose author drew one flow from centre to centre, right
        // through the shapes. Only that one is touched.
        Diagram d = bare();
        d.edge("F1")->points = {d.node("Start")->rect.center(), d.node("Fill")->rect.center()};
        const QVector<QPointF> untouched = d.edge("F2")->points;
        Diagram loaded;
        QVERIFY(BpmnIO::load(BpmnIO::save(d, nullptr), loaded, nullptr));
        Layout::finishImport(loaded);
        QCOMPARE(loaded.meta.value("redrawn").toInt(), 1);
        QCOMPARE(loaded.edge("F2")->points, untouched);
        QCOMPARE(loaded.edge("F1")->points.first(), QPointF(loaded.node("Start")->rect.right(), loaded.node("Start")->rect.center().y()));

        // When much of the drawing is like that, all flows are drawn alike.
        d.edge("F5")->points = {QPointF(d.node("Start")->rect.center().x(), d.node("Ok")->rect.center().y() + 3),
                                QPointF(d.node("End")->rect.left(), d.node("End")->rect.center().y())};
        QVERIFY(BpmnIO::load(BpmnIO::save(d, nullptr), loaded, nullptr));
        Layout::finishImport(loaded);
        QCOMPARE(loaded.meta.value("redrawn").toInt(), 6);
        QCOMPARE(flowsThroughShapes(loaded), QStringList());
        for (const auto &e : loaded.edges)
            for (int i = 0; e.type == "bpmn:sequenceFlow" && i + 1 < e.points.size(); ++i)
                QVERIFY2(qAbs(e.points[i].x() - e.points[i + 1].x()) < 0.5 || qAbs(e.points[i].y() - e.points[i + 1].y()) < 0.5,
                         qPrintable(e.id));
    }

    void slightlyMisalignedShapesStillGetAStraightFlow()
    {
        Document doc;
        const QString a = doc.addNode("bpmn:task", 200, 200), b = doc.addNode("bpmn:task", 500, 200);
        doc.setSelection({b});
        doc.beginMove();
        doc.moveBy(QPointF(0, 6));
        doc.endMove();
        const QString flow = doc.connectNodes(a, b);
        QCOMPARE(doc.diagram().edge(flow)->points.size(), 2);

        // Redrawing every flow keeps the shapes where they are.
        const QRectF before = doc.diagram().node(b)->rect;
        doc.rerouteFlows();
        QCOMPARE(doc.diagram().node(b)->rect, before);
        QCOMPARE(doc.diagram().edge(flow)->points.size(), 2);
        doc.undo();
        QVERIFY(doc.canRedo());
    }

    void assistantRepliesAreSplitIntoTextAndOperations()
    {
        QJsonArray ops;
        const QString shown = Assistant::extractOps(
            "I will add a step.\n\n```bpmops\n[{\"op\":\"add\",\"type\":\"bpmn:task\",\"name\":\"X\"}]\n```\n", &ops);
        QCOMPARE(shown, QString("I will add a step."));
        QCOMPARE(ops.size(), 1);

        // Ordinary JSON in an answer is not mistaken for changes.
        QJsonArray none;
        const QString kept = Assistant::extractOps("Example:\n```json\n{\"a\": 1}\n```", &none);
        QVERIFY(none.isEmpty());
        QVERIFY(kept.contains("\"a\": 1"));
    }

    void assistantPromptCarriesTheDiagramAndSelection()
    {
        Document doc;
        doc.addNode("bpmn:task", 100, 100);
        doc.rename(doc.selection().first(), "Check the order");
        Assistant assistant(&doc);
        const QString prompt = assistant.buildPrompt("What is this?");
        QVERIFY(prompt.contains("Check the order"));
        QVERIFY(prompt.contains("Selected by the user"));
        QVERIFY(prompt.endsWith("User: What is this?"));
        QVERIFY(Assistant::systemPrompt().contains("bpmn:userTask"));
    }

    void projectListsWhatIsInItsFolder()
    {
        QTemporaryDir dir;
        QDir(dir.path()).mkpath("notes");
        QDir(dir.path()).mkpath(".git");
        QDir(dir.path()).mkpath("node_modules");
        write(dir.path() + "/leave.bpmn", kBare);
        write(dir.path() + "/exported.xml", kBare);
        write(dir.path() + "/notes/roles.md", "# Roles\n\nMara signs off.\n");
        write(dir.path() + "/board.png", "not really a picture");
        write(dir.path() + "/.git/config", "x");
        write(dir.path() + "/node_modules/tool.js", "x");

        Project project(false);
        QVERIFY(!project.openFolder(dir.path() + "/missing"));
        QVERIFY(project.openFolder(dir.path()));
        QCOMPARE(project.name(), QFileInfo(dir.path()).fileName());
        QHash<QString, QString> kinds;
        for (const auto &v : project.files())
            kinds.insert(v.toMap().value("path").toString(), v.toMap().value("kind").toString());
        QCOMPARE(kinds.value("leave.bpmn"), QString("diagram"));
        QCOMPARE(kinds.value("exported.xml"), QString("diagram"));
        QCOMPARE(kinds.value("notes"), QString("folder"));
        QCOMPARE(kinds.value("notes/roles.md"), QString("text"));
        QCOMPARE(kinds.value("board.png"), QString("image"));
        // Tooling and hidden folders are not the project's material.
        QCOMPARE(project.fileCount(), 4);
        QVERIFY(project.contains(dir.path() + "/notes/roles.md"));
        QVERIFY(!project.contains("/etc/hostname"));
    }

    void projectTakesFilesInWithoutReplacingAny()
    {
        QTemporaryDir dir, elsewhere;
        write(elsewhere.path() + "/plan.txt", "new");
        write(dir.path() + "/plan.txt", "old");
        Project project(false);
        QVERIFY(project.openFolder(dir.path()));
        QCOMPARE(project.addFiles({elsewhere.path() + "/plan.txt"}), 1);
        QFile kept(dir.path() + "/plan.txt"), copy(dir.path() + "/plan 2.txt");
        QVERIFY(kept.open(QIODevice::ReadOnly) && copy.open(QIODevice::ReadOnly));
        QCOMPARE(kept.readAll(), QByteArray("old"));
        QCOMPARE(copy.readAll(), QByteArray("new"));

        // A new project is a new folder, opened right away.
        Project fresh(false);
        QVERIFY(fresh.create(elsewhere.path() + "/Order handling"));
        QCOMPARE(fresh.name(), QString("Order handling"));
        QVERIFY(QFileInfo(elsewhere.path() + "/Order handling").isDir());
        QVERIFY(!fresh.create(elsewhere.path() + "/plan.txt"));

        QCOMPARE(project.newNote("Open questions"), QString("Open questions.md"));
        QCOMPARE(project.newNote("Open questions"), QString("Open questions 2.md"));
        QCOMPARE(project.fileCount(), 4);
    }

    void assistantIsToldAboutTheProject()
    {
        QTemporaryDir dir;
        write(dir.path() + "/leave.bpmn", kBare);
        write(dir.path() + "/other.bpmn", kBare);
        write(dir.path() + "/roles.md", "Mara signs off repairs over 300 EUR.\n");
        write(dir.path() + "/huge.txt", QByteArray(400000, 'x'));
        write(dir.path() + "/board.png", QByteArray("\x89PNG\0\0", 6));

        Project project(false);
        QVERIFY(project.openFolder(dir.path()));
        Document doc;
        QVERIFY(doc.open(dir.path() + "/leave.bpmn"));
        Assistant assistant(&doc);
        QVERIFY(!assistant.buildPrompt("Hi").contains("Mara"));
        assistant.setProject(&project);
        const QString prompt = assistant.buildPrompt("Who signs off?");
        QVERIFY(prompt.contains("Mara signs off repairs"));
        QVERIFY(prompt.contains(", the open diagram)"));
        // The other diagram comes along as structure; the open one only once.
        QVERIFY(prompt.contains("=== other.bpmn (diagram, as JSON) ==="));
        QVERIFY(!prompt.contains("=== leave.bpmn"));
        // Images are listed, to be looked at on demand; long notes are cut.
        QVERIFY(prompt.contains("- board.png (image"));
        QVERIFY(prompt.contains("cut here"));
        QVERIFY(prompt.toUtf8().size() < 200000);
        QVERIFY(prompt.endsWith("User: Who signs off?"));
        QVERIFY(Assistant::systemPrompt(true).contains("read-only"));
        QVERIFY(Assistant::systemPrompt(false).contains("cannot run tools"));

        // What does not fit is named, so the assistant can read it itself.
        QVERIFY(project.context(doc.filePath(), 2000).contains("Not included here for size"));
    }

    void everySaveKeepsAVersionThatCanBeBroughtBack()
    {
        QTemporaryDir dir;
        const QString path = dir.path() + "/leave.bpmn";
        write(path, kBare);
        Project project(false);
        QVERIFY(project.openFolder(dir.path()));
        Document doc;
        QVERIFY(doc.open(path));
        QVERIFY(doc.versions().isEmpty());
        const int before = doc.diagram().nodes.size();

        doc.addNode("bpmn:task", 40, 40);
        doc.rename(doc.selection().first(), "Added later");
        QVERIFY(doc.save());
        // The file as it arrived, and the state just saved.
        QCOMPARE(doc.versions().size(), 2);
        QVERIFY(doc.save());
        QCOMPARE(doc.versions().size(), 2);
        // The copies travel with the project, out of sight of its file list.
        QVERIFY(doc.versions().first().toMap().value("id").toString().startsWith(dir.path() + "/.swimlane/versions/leave.bpmn/"));
        QCOMPARE(project.fileCount(), 1);

        QVERIFY(doc.restoreVersion(doc.versions().last().toMap().value("id").toString()));
        QCOMPARE(doc.diagram().nodes.size(), before);
        QVERIFY(doc.dirty());
        // Restoring is a step like any other.
        doc.undo();
        QCOMPARE(doc.diagram().nodes.size(), before + 1);
        doc.redo();
        QCOMPARE(doc.diagram().nodes.size(), before);
        project.close();
    }

    void notesDataAndStickersSurviveABpmnFile()
    {
        Diagram d = bare();
        Node *task = nullptr;
        for (auto &n : d.nodes)
            if (Types::isActivity(n.type)) { task = &n; break; }
        QVERIFY(task);
        const QString taskId = task->id;
        task->props["notes"] = "Needs **two** approvals.\n\n- over 300 EUR\n- <urgent> & more";
        task->props["data"] = "orderId: string - the order number\namount: decimal";
        QVERIFY(!d.edges.isEmpty());
        const QString flowId = d.edges.first().id;
        d.edges.first().props["notes"] = "Only on weekdays.";
        const Ops::Result added = Ops::apply(d, QJsonArray{QJsonObject{{"op", "add"}, {"id", "Sticky"}, {"type", "bpmn:sticker"},
                                                                       {"name", "Ask Mara about this"}, {"props", QJsonObject{{"sticker", "pink"}}}}});
        QVERIFY2(added.errors.isEmpty(), qPrintable(added.errors.join("; ")));
        // A sticker is a text annotation underneath, so BPMN can hold it.
        QCOMPARE(d.node("Sticky")->type, QString("bpmn:textAnnotation"));
        QVERIFY(!d.hasNonBpmn());

        QString error;
        const QByteArray xml = BpmnIO::save(d, &error);
        QVERIFY2(!xml.isEmpty(), qPrintable(error));
        QVERIFY(xml.contains("textFormat=\"text/markdown\""));
        QVERIFY(xml.contains("xmlns:swim"));
        Diagram again;
        QVERIFY2(BpmnIO::load(xml, again, &error), qPrintable(error));
        QCOMPARE(again.node(taskId)->props.value("notes").toString(), d.node(taskId)->props.value("notes").toString());
        QCOMPARE(again.node(taskId)->props.value("data").toString(), d.node(taskId)->props.value("data").toString());
        QCOMPARE(again.edge(flowId)->props.value("notes").toString(), QString("Only on weekdays."));
        QCOMPARE(again.node("Sticky")->props.value("sticker").toString(), QString("pink"));
        QCOMPARE(again.node("Sticky")->name, QString("Ask Mara about this"));
        // Written once, not doubled, on the second trip.
        const QByteArray twice = BpmnIO::save(again, &error);
        QCOMPARE(twice.count("Needs **two** approvals"), 1);

        // The assistant and the commands see what is written down.
        const QByteArray described = QJsonDocument(again.describe()).toJson();
        QVERIFY(described.contains("Needs **two** approvals"));
        QVERIFY(Types::hasDetails(again.node(taskId)->props));
        QVERIFY(!Types::hasDetails(again.node("Sticky")->props));

        // Drawn with the mark and the sticker, in every format.
        QTemporaryDir dir;
        QVERIFY2(Render::exportFile(again, dir.path() + "/marked.svg", false, QColor("#FFD60A"), &error), qPrintable(error));
    }

    void aDocumentTurnsANoteIntoAStickerAndBack()
    {
        Document doc;
        const QString id = doc.addNode("bpmn:sticker", 100, 100);
        QCOMPARE(doc.selected().value("type").toString(), QString("bpmn:sticker"));
        QCOMPARE(doc.selected().value("sticker").toString(), QString("yellow"));
        doc.setProp(id, "notes", "More about this");
        QCOMPARE(doc.selected().value("notes").toString(), QString("More about this"));
        doc.setType(id, "bpmn:textAnnotation");
        QCOMPARE(doc.selected().value("type").toString(), QString("bpmn:textAnnotation"));
        doc.setType(id, "bpmn:sticker");
        QCOMPARE(doc.selected().value("sticker").toString(), QString("yellow"));
        doc.undo();
        QCOMPARE(doc.selected().value("type").toString(), QString("bpmn:textAnnotation"));        // Undo brings back what a property held before.
        doc.setProp(id, "notes", "Changed");
        doc.undo();
        QCOMPARE(doc.selected().value("notes").toString(), QString("More about this"));
    }

    void coloursAndLabelsSurviveABpmnFile()
    {
        Diagram d = bare();
        QString taskId;
        for (auto &n : d.nodes)
            if (Types::isActivity(n.type)) { taskId = n.id; break; }
        QVERIFY(!taskId.isEmpty() && !d.edges.isEmpty());
        const QString flowId = d.edges.first().id;
        // A file that never used colours is not given a palette.
        QString error;
        QVERIFY(!BpmnIO::save(d, &error).contains("swim:palette"));

        const Ops::Result done = Ops::apply(d, QJsonArray{
            QJsonObject{{"op", "color"}, {"name", "Urgent"}, {"value", "#ff0000"}},
            QJsonObject{{"op", "set"}, {"id", taskId}, {"props", QJsonObject{{"color", "urgent"}, {"labels", QJsonArray{"manual", " GDPR ", "manual"}}}}},
            QJsonObject{{"op", "set"}, {"id", flowId}, {"props", QJsonObject{{"color", "blue"}, {"labels", "happy path, checked"}}}}});
        QVERIFY2(done.errors.isEmpty(), qPrintable(done.errors.join("; ")));
        QCOMPARE(d.colorOf(d.node(taskId)->props), QColor("#ff0000"));
        QCOMPARE(Types::labelsOf(d.node(taskId)->props), QStringList({"manual", "GDPR"}));
        QVERIFY(Types::hasDetails(d.node(taskId)->props));
        // A colour that is not in the palette is refused.
        const Ops::Result refused = Ops::apply(d, QJsonArray{QJsonObject{{"op", "set"}, {"id", taskId}, {"props", QJsonObject{{"color", "mauve"}}}}});
        QCOMPARE(refused.errors.size(), 1);

        const QByteArray xml = BpmnIO::save(d, &error);
        QVERIFY2(!xml.isEmpty(), qPrintable(error));
        Diagram again;
        QVERIFY2(BpmnIO::load(xml, again, &error), qPrintable(error));
        QCOMPARE(again.colors().size(), 8);
        QCOMPARE(again.colorOf(again.node(taskId)->props), QColor("#ff0000"));
        QCOMPARE(again.colorName(again.edge(flowId)->props), QString("Blue"));
        QCOMPARE(Types::labelsOf(again.edge(flowId)->props), QStringList({"happy path", "checked"}));
        QCOMPARE(BpmnIO::save(again, &error).count("swim:palette"), 1);
        // And in Swimlane's own format.
        const Diagram native = Diagram::fromJson(d.toJson());
        QCOMPARE(native.colorOf(native.node(taskId)->props), QColor("#ff0000"));
        QVERIFY(d.describe().contains("colors"));
    }

    void deletingAColourReturnsItsElementsToTheUsualOne()
    {
        Document doc;
        const QString a = doc.addNode("bpmn:task", 100, 100);
        const QString b = doc.addNode("bpmn:task", 300, 100);
        const QString flow = doc.connectNodes(a, b);
        const QString colour = doc.addColor("Risky", "#aa00cc");
        QVERIFY(!colour.isEmpty());
        QCOMPARE(doc.colors().size(), 8);
        doc.setSelection({a, flow});
        doc.colorSelection(colour);
        QCOMPARE(doc.colorUse(colour), 2);
        QCOMPARE(doc.diagram().colorOf(doc.diagram().edge(flow)->props), QColor("#aa00cc"));
        // Changing the colour changes everything that uses it.
        doc.changeColor(colour, "Risk", "#00aa00");
        QCOMPARE(doc.diagram().colorOf(doc.diagram().node(a)->props), QColor("#00aa00"));
        QCOMPARE(doc.diagram().colorName(doc.diagram().node(a)->props), QString("Risk"));

        doc.removeColor(colour);
        QCOMPARE(doc.colors().size(), 7);
        QVERIFY(!doc.diagram().node(a)->props.contains("color"));
        QVERIFY(!doc.diagram().edge(flow)->props.contains("color"));
        QVERIFY(!doc.diagram().colorOf(doc.diagram().node(a)->props).isValid());
        // One step back, and both the colour and its use return.
        doc.undo();
        QCOMPARE(doc.colors().size(), 8);
        QCOMPARE(doc.colorUse(colour), 2);
    }

    void searchFindsByNameNotesLabelsAndColour()
    {
        Document doc;
        const QString a = doc.addNode("bpmn:userTask", 100, 100);
        const QString b = doc.addNode("bpmn:task", 300, 100);
        const QString flow = doc.connectNodes(a, b);
        doc.rename(a, "Check the order");
        doc.rename(b, "Send invoice");
        doc.setProp(b, "notes", "Only after the order was checked.");
        doc.addLabel(b, "finance, manual");
        doc.addLabel(b, "Manual");
        QCOMPARE(doc.selected().value("count").toInt() >= 0, true);
        QCOMPARE(Types::labelsOf(doc.diagram().node(b)->props), QStringList({"finance", "manual"}));
        QCOMPARE(doc.knownLabels(), QStringList({"finance", "manual"}));
        doc.setSelection({flow});
        doc.colorSelection("red");

        const Diagram &d = doc.diagram();
        QCOMPARE(d.find("ORDER"), QStringList({a, b}));
        QCOMPARE(d.find("order check"), QStringList({a, b}));
        QCOMPARE(d.find("finance"), QStringList({b}));
        QCOMPARE(d.find("user task"), QStringList({a}));
        QCOMPARE(d.find("red"), QStringList({flow}));
        QVERIFY(d.find("nowhere").isEmpty());
        QVERIFY(d.find("  ").isEmpty());
        doc.removeLabel(b, "finance");
        QVERIFY(doc.diagram().find("finance").isEmpty());

        // Drawing with hits must not disturb drawing without.
        QImage image(600, 300, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::white);
        QPainter painter(&image);
        const QStringList hits = doc.diagram().find("invoice");
        const QSet<QString> set(hits.begin(), hits.end());
        Render::paint(painter, doc.diagram(), Style::lightStyle(QColor("#FFD60A")), &set);
        painter.end();
        // The hit is drawn in full, the other task faint.
        const QColor hitEdge = image.pixelColor(300, 140), fadedEdge = image.pixelColor(100, 140);
        QVERIFY2(hitEdge.lightness() < 120, qPrintable(hitEdge.name()));
        QVERIFY2(fadedEdge.lightness() > 150, qPrintable(fadedEdge.name()));
    }

    // No test inherits the project another one opened.
    void init() { History::setProject({}); }

    void newDiagramsBecomeFilesOfTheProject()
    {
        QTemporaryDir dir;
        Project project(false);
        QVERIFY(project.openFolder(dir.path()));
        const QString process = project.newDiagram("Orders", "bpmn");
        const QString decision = project.newDiagram("Discount", "dmn");
        const QString caseModel = project.newDiagram("Complaint", "cmmn");
        QCOMPARE(process, dir.path() + "/Orders.bpmn");
        QCOMPARE(decision, dir.path() + "/Discount.dmn");
        QCOMPARE(caseModel, dir.path() + "/Complaint.cmmn");
        // A second one of the same name does not replace the first.
        QCOMPARE(project.newDiagram("Discount", "dmn"), dir.path() + "/Discount 2.dmn");
        QCOMPARE(project.fileCount(), 4);

        // Each opens as its notation and saves back into its own file.
        Document doc;
        QVERIFY(doc.open(decision));
        QCOMPARE(doc.notation(), QString("dmn"));
        QVERIFY(doc.canSaveInPlace());
        QVERIFY(doc.open(caseModel));
        QCOMPARE(doc.notation(), QString("cmmn"));
        QVERIFY(doc.canSaveInPlace());
        QVERIFY(doc.open(process));
        QVERIFY(doc.canSaveInPlace());
    }

    void theAssistantsStepsCanBeFollowed()
    {
        Document doc;
        Assistant assistant(&doc);
        QSignalSpy progress(&assistant, &Assistant::progressChanged);
        // The tool's events arrive in pieces that do not end at line ends.
        auto line = [](const QJsonObject &o) { return QJsonDocument(o).toJson(QJsonDocument::Compact) + "\n"; };
        auto delta = [&](const QString &kind, const QString &key, const QString &text) {
            return line({{"type", "stream_event"}, {"event", QJsonObject{{"type", "content_block_delta"},
                         {"delta", QJsonObject{{"type", kind}, {key, text}}}}}});
        };
        const QByteArray turn = line({{"type", "stream_event"}, {"event", QJsonObject{{"type", "message_start"}}}});
        const QByteArray stream = turn + delta("text_delta", "text", "Let me look at the notes.")
            + line({{"type", "assistant"}, {"message", QJsonObject{{"content", QJsonArray{
                  QJsonObject{{"type", "tool_use"}, {"name", "Read"}, {"input", QJsonObject{{"file_path", "notes/rules.md"}}}},
                  QJsonObject{{"type", "tool_use"}, {"name", "Grep"}, {"input", QJsonObject{{"pattern", "refund"}}}}}}}}})
            + turn + delta("thinking_delta", "thinking", "")
            + delta("text_delta", "text", "The refund step is missing.\n\n```bpmops\n[{\"op\"");
        assistant.feed(stream.left(70));
        assistant.feed(stream.mid(70));
        QCOMPARE(assistant.steps(), (QStringList{"Reads notes/rules.md", "Searches the project for “refund”", "Let me look at the notes."}));
        // The answer is read along as it is written, without the operations.
        QCOMPARE(assistant.draft(), QString("The refund step is missing."));
        QVERIFY(progress.count() > 0);
    }

    void aDecisionCanShowItsRulesInTheDiagram()
    {
        QTemporaryDir dir;
        QVERIFY(QFile::copy(QString(SRCDIR) + "/../examples/cover.dmn", dir.path() + "/cover.dmn"));
        Document doc;
        QVERIFY(doc.open(dir.path() + "/cover.dmn"));
        QString id;
        for (const auto &n : doc.diagram().nodes)
            if (n.type == "dmn:decision") id = n.id;
        const QRectF folded = doc.diagram().node(id)->rect;
        // The count sits on the top middle of the shape.
        QCOMPARE(Render::tableMark(*doc.diagram().node(id)).center().x(), folded.center().x());
        QCOMPARE(Render::tableMark(*doc.diagram().node(id)).center().y(), folded.top());

        // How everything stood and ran before.
        QHash<QString, QRectF> places;
        QHash<QString, QVector<QPointF>> lines;
        for (const auto &n : doc.diagram().nodes) places[n.id] = n.rect;
        for (const auto &e : doc.diagram().edges) lines[e.id] = e.points;
        auto asBefore = [&] {
            for (const auto &n : doc.diagram().nodes) if (n.rect != places.value(n.id)) return false;
            for (const auto &e : doc.diagram().edges) if (e.points != lines.value(e.id)) return false;
            return true;
        };
        doc.showTable(id, true);
        QVERIFY(!asBefore());
        doc.showTable(id, false);
        QVERIFY(asBefore());

        doc.showTable(id, true);
        const QRectF open = doc.diagram().node(id)->rect;
        const QSizeF table = Render::tableSize(doc.diagram().node(id)->props.value("table").toMap());
        QVERIFY(open.width() >= table.width() && open.height() > table.height());
        QCOMPARE(open.topLeft(), folded.topLeft());
        // Nothing ends up underneath it.
        for (const auto &n : doc.diagram().nodes)
            QVERIFY(n.id == id || !n.rect.intersects(open));
        // It is still that way after saving and opening, and folds back.
        QVERIFY(doc.save());
        QVERIFY(doc.open(dir.path() + "/cover.dmn"));
        QVERIFY(doc.diagram().node(id)->props.value("expanded").toBool());
        QCOMPARE(doc.diagram().node(id)->rect.size(), open.size());
        // Folding after a save and a fresh start still leads all the way back.
        doc.showTable(id, false);
        QCOMPARE(doc.diagram().node(id)->rect.size(), folded.size());
        QVERIFY(asBefore());
        doc.undo();
        QCOMPARE(doc.diagram().node(id)->rect.size(), open.size());
    }

    void caseModelsKeepTheirStepsInsideTheirStages()
    {
        // Laid out from nothing, a stage is drawn around what it holds.
        Diagram d;
        const QJsonArray ops{
            QJsonObject{{"op", "add"}, {"id", "Case"}, {"type", "cmmn:casePlan"}, {"name", "Complaint"}},
            QJsonObject{{"op", "add"}, {"id", "S1"}, {"type", "cmmn:stage"}, {"name", "Check"}, {"parent", "Case"}},
            QJsonObject{{"op", "add"}, {"id", "S2"}, {"type", "cmmn:stage"}, {"name", "Decide"}, {"parent", "Case"}},
            QJsonObject{{"op", "add"}, {"id", "Ev"}, {"type", "cmmn:eventListener"}, {"name", "Arrived"}, {"parent", "Case"}},
            QJsonObject{{"op", "add"}, {"id", "T1"}, {"type", "cmmn:humanTask"}, {"name", "Read it"}, {"parent", "S1"}},
            QJsonObject{{"op", "add"}, {"id", "T2"}, {"type", "cmmn:humanTask"}, {"name", "Ask back"}, {"parent", "S1"}},
            QJsonObject{{"op", "add"}, {"id", "T3"}, {"type", "cmmn:decisionTask"}, {"name", "Rate it"}, {"parent", "S2"},
                        {"props", QJsonObject{{"link", "cover.dmn"}, {"labels", QJsonArray{"rules"}}}}},
            QJsonObject{{"op", "connect"}, {"from", "Ev"}, {"to", "T1"}},
            QJsonObject{{"op", "connect"}, {"from", "T1"}, {"to", "T2"}, {"name", "Gaps"}},
            QJsonObject{{"op", "connect"}, {"from", "T2"}, {"to", "T3"}, {"name", "Clear"}},
            QJsonObject{{"op", "layout"}}};
        QCOMPARE(Ops::apply(d, ops).applied, int(ops.size()));
        auto rect = [&](const char *id) { return d.node(id)->rect; };
        for (const char *id : {"S1", "S2", "Ev"}) QVERIFY2(rect("Case").contains(rect(id)), id);
        for (const char *id : {"T1", "T2"}) QVERIFY2(rect("S1").contains(rect(id)), id);
        QVERIFY(rect("S2").contains(rect("T3")));
        QVERIFY(!rect("S1").intersects(rect("S2")));
        // What a connector leads to stands further right.
        QVERIFY(rect("T1").right() < rect("T2").left());
        QVERIFY(rect("S1").right() < rect("S2").left());

        // The file keeps what CMMN has no word for: the name on a
        // connector, a link, labels.
        QString error;
        const QByteArray saved = CmmnIO::save(d, &error);
        QVERIFY2(!saved.isEmpty(), qPrintable(error));
        Diagram again;
        QVERIFY2(CmmnIO::load(saved, again, &error), qPrintable(error));
        QStringList names, ids;
        for (const auto &e : again.edges) { names << e.name; ids << e.id; }
        names.sort();
        QCOMPARE(names, (QStringList{"", "Clear", "Gaps"}));
        QCOMPARE(again.node("T3")->props.value("link").toString(), QString("cover.dmn"));
        QCOMPARE(Types::labelsOf(again.node("T3")->props), QStringList{"rules"});
        QVERIFY(again.node("S1")->rect.contains(again.node("T1")->rect));
        // Saving twice does not grow the ids.
        Diagram third;
        QVERIFY(CmmnIO::load(CmmnIO::save(again, &error), third, &error));
        QStringList later;
        for (const auto &e : third.edges) later << e.id;
        QCOMPARE(later, ids);
    }

    void decisionModelsKeepADecisionAndItsInputsTogether()
    {
        Diagram d;
        auto add = [](const char *id, const char *type) { return QJsonObject{{"op", "add"}, {"id", id}, {"type", type}, {"name", id}}; };
        auto link = [](const char *from, const char *to) { return QJsonObject{{"op", "connect"}, {"from", from}, {"to", to}}; };
        const QJsonArray ops{add("Final", "dmn:decision"), add("Risk", "dmn:decision"), add("Afford", "dmn:decision"),
                             add("Score", "dmn:inputData"), add("History", "dmn:inputData"), add("Income", "dmn:inputData"),
                             add("Policy", "dmn:knowledgeSource"),
                             link("Risk", "Final"), link("Afford", "Final"), link("Score", "Risk"), link("History", "Risk"),
                             link("Income", "Afford"), link("Policy", "Final"), QJsonObject{{"op", "layout"}, {"groups", true}}};
        QCOMPARE(Ops::apply(d, ops).applied, int(ops.size()));
        auto rect = [&](const char *id) { return d.node(id)->rect; };
        // What is required stands left of what requires it, the inputs left
        // of their own decision and level with it.
        QVERIFY(rect("Risk").right() < rect("Final").left());
        QVERIFY(rect("Afford").right() < rect("Final").left());
        QCOMPARE(rect("Risk").left(), rect("Afford").left());
        QVERIFY(rect("Score").right() < rect("Risk").left());
        QVERIFY(rect("History").right() < rect("Risk").left());
        QVERIFY(rect("Income").right() < rect("Afford").left());
        QCOMPARE(rect("Income").center().y(), rect("Afford").center().y());
        // Risk with its two inputs comes before Afford with its one.
        QVERIFY(std::max(rect("History").bottom(), rect("Risk").bottom()) < std::min(rect("Income").top(), rect("Afford").top()));
        // The source of knowledge stands right above its decision.
        QVERIFY(rect("Policy").bottom() < rect("Final").top());
        QVERIFY(rect("Policy").left() < rect("Final").right() && rect("Policy").right() > rect("Final").left());
        QVector<const Node *> groups, shapes;
        for (const auto &n : d.nodes) (Types::isGroup(n.type) ? groups : shapes) << &n;
        for (const Node *a : shapes)
            for (const Node *b : shapes)
                QVERIFY2(a == b || !a->rect.intersects(b->rect), qPrintable(a->id + " on " + b->id));
        for (const auto &e : d.edges) QVERIFY(e.points.size() >= 2);

        // One group per decision with company, around exactly that company.
        QCOMPARE(groups.size(), 3);
        for (const Node *g : groups) {
            QCOMPARE(g->type, QString("dmn:group"));
            int held = 0;
            for (const Node *n : shapes) {
                const bool in = g->rect.contains(n->rect);
                QVERIFY2(in || !g->rect.intersects(n->rect), qPrintable(n->id));
                held += in;
            }
            QVERIFY(held >= 2);
        }
        for (const Node *a : groups)
            for (const Node *b : groups) QVERIFY(a == b || !a->rect.intersects(b->rect));

        // Groups are DMN's own artifact: they survive the file, and arranging
        // again neither loses nor doubles them.
        QString error;
        const QByteArray xml = DmnIO::save(d, &error);
        QVERIFY2(error.isEmpty(), qPrintable(error));
        QVERIFY(xml.indexOf("<group ") > xml.indexOf("<decision "));
        Diagram again;
        QVERIFY(DmnIO::load(xml, again, &error));
        Layout::groupDecisions(again);
        int count = 0;
        for (const auto &n : again.nodes)
            if (Types::isGroup(n.type)) {
                ++count;
                QVERIFY(n.rect.contains(again.node("Final")->rect) || n.rect.contains(again.node("Risk")->rect)
                        || n.rect.contains(again.node("Afford")->rect));
            }
        QCOMPARE(count, 3);
    }

    void renamingAFileTakesItsTabAndVersionsAlong()
    {
        QTemporaryDir dir;
        write(dir.path() + "/a.bpmn", kBare);
        write(dir.path() + "/b.bpmn", kBare);
        Project project(false);
        QVERIFY(project.openFolder(dir.path()));
        Document doc;
        QObject::connect(&project, &Project::renamed, &doc, &Document::fileRenamed);
        QVERIFY(doc.open(dir.path() + "/a.bpmn"));
        doc.addColor("Risky", "#aa00cc");
        QVERIFY(doc.save());
        const int kept = doc.versions().size();
        QVERIFY(kept > 0);

        // Without an ending the old one stays.
        QCOMPARE(project.rename("a.bpmn", "orders"), QString("orders.bpmn"));
        QVERIFY(!QFile::exists(dir.path() + "/a.bpmn"));
        QCOMPARE(doc.filePath(), dir.path() + "/orders.bpmn");
        QCOMPARE(doc.title(), QString("orders"));
        QCOMPARE(doc.versions().size(), kept);
        QVERIFY(doc.save());
        QVERIFY(QFile::exists(dir.path() + "/orders.bpmn"));

        // Never over another file, out of the folder, or into hiding.
        QCOMPARE(project.rename("orders.bpmn", "b.bpmn"), QString());
        QCOMPARE(project.rename("orders.bpmn", "../out.bpmn"), QString());
        QCOMPARE(project.rename("orders.bpmn", ".hidden.bpmn"), QString());
        QVERIFY(QFile::exists(dir.path() + "/orders.bpmn"));
        QVERIFY(QFile::exists(dir.path() + "/b.bpmn"));
    }

    void coloursGivenOutsideTheWindowSurviveOpening()
    {
        // A command or the assistant colours a file of a project while the
        // project's palette knows nothing of that colour.
        QTemporaryDir dir;
        write(dir.path() + "/a.bpmn", kBare);
        write(dir.path() + "/b.bpmn", kBare);
        Project project(false);
        QVERIFY(project.openFolder(dir.path()));
        Document doc;
        QVERIFY(doc.open(dir.path() + "/a.bpmn"));
        doc.addColor("Risky", "#aa00cc");
        QVERIFY(doc.save());

        Diagram d;
        QString error;
        QVERIFY(Files::load(dir.path() + "/b.bpmn", d, &error));
        QString taskId;
        for (const auto &n : d.nodes)
            if (Types::isActivity(n.type)) { taskId = n.id; break; }
        const QJsonArray ops{QJsonObject{{"op", "color"}, {"name", "Hot"}, {"value", "#ff5500"}},
                             QJsonObject{{"op", "set"}, {"id", taskId}, {"props", QJsonObject{{"color", "Hot"}}}}};
        QCOMPARE(Ops::apply(d, ops).applied, 2);
        QVERIFY(Files::save(dir.path() + "/b.bpmn", d, &error));

        QVERIFY(doc.open(dir.path() + "/b.bpmn"));
        QCOMPARE(doc.diagram().colorOf(doc.diagram().node(taskId)->props), QColor("#ff5500"));
        QCOMPARE(doc.diagram().colorName(doc.diagram().node(taskId)->props), QString("Hot"));
        QVariantList shared;
        QVERIFY(Palette::read(dir.path(), &shared));
        QCOMPARE(shared.size(), 9);
    }

    void aProjectSharesOnePaletteAmongItsDiagrams()
    {
        QTemporaryDir dir;
        write(dir.path() + "/a.bpmn", kBare);
        write(dir.path() + "/b.bpmn", kBare);
        Project project(false);
        QVERIFY(project.openFolder(dir.path()));
        Document doc;
        QObject::connect(&project, &Project::changed, &doc, &Document::projectChanged);

        QVERIFY(doc.open(dir.path() + "/a.bpmn"));
        // Nothing is written until a colour is used or the palette edited.
        QVERIFY(!QFile::exists(dir.path() + "/.swimlane/palette.json"));
        const QString colour = doc.addColor("Risky", "#aa00cc");
        QVERIFY(QFile::exists(dir.path() + "/.swimlane/palette.json"));
        QVERIFY(doc.save());

        // The other diagram never saw the palette, and has it all the same.
        QVERIFY(doc.open(dir.path() + "/b.bpmn"));
        QCOMPARE(doc.colors().size(), 8);
        QString taskId;
        for (const auto &n : doc.diagram().nodes)
            if (Types::isActivity(n.type)) { taskId = n.id; break; }
        doc.setSelection({taskId});
        doc.colorSelection(colour);
        QVERIFY(doc.save());

        // Deleted while b is closed: b loses the colour when it is opened.
        QVERIFY(doc.open(dir.path() + "/a.bpmn"));
        doc.removeColor(colour);
        QVERIFY(doc.save());
        QVERIFY(doc.open(dir.path() + "/b.bpmn"));
        QCOMPARE(doc.colors().size(), 7);
        QVERIFY(!doc.diagram().colorOf(doc.diagram().node(taskId)->props).isValid());
        // Undoing the deletion in a brings it back for the project.
        QVERIFY(doc.open(dir.path() + "/a.bpmn"));
        doc.addColor("Again", "#112233");
        doc.undo();
        QVariantList shared;
        QVERIFY(Palette::read(dir.path(), &shared));
        QCOMPARE(shared.size(), 7);

        // A new diagram in the project starts with the project's palette,
        // and the list of files does not show the palette.
        doc.changeColor("red", "Blocker", "");
        doc.newDiagram();
        QCOMPARE(doc.colors().first().toMap().value("name").toString(), QString("Blocker"));
        QCOMPARE(project.fileCount(), 2);
        project.close();
        doc.newDiagram();
        QCOMPARE(doc.colors().first().toMap().value("name").toString(), QString("Red"));
    }

    void searchFiltersByLabelAndColourAndAcrossTheProject()
    {
        QTemporaryDir dir;
        write(dir.path() + "/a.bpmn", kBare);
        write(dir.path() + "/b.bpmn", kBare);
        write(dir.path() + "/roles.md", "first");
        Project project(false);
        QVERIFY(project.openFolder(dir.path()));
        Document doc;
        QVERIFY(doc.open(dir.path() + "/a.bpmn"));
        QString taskId;
        for (const auto &n : doc.diagram().nodes)
            if (Types::isActivity(n.type)) { taskId = n.id; break; }
        doc.addLabel(taskId, "needs review, review");
        doc.setSelection({taskId});
        doc.colorSelection("red");
        // A plain word matches inside labels, the filter only the whole label.
        QCOMPARE(doc.diagram().find("review").size(), 1);
        QCOMPARE(doc.diagram().find("label:review"), QStringList({taskId}));
        QCOMPARE(doc.diagram().find("label:\"needs review\" color:red"), QStringList({taskId}));
        QVERIFY(doc.diagram().find("label:needs").isEmpty());
        QVERIFY(doc.diagram().find("color:blue").isEmpty());
        QVERIFY(doc.save());
        // Other BPMN tools find the colour in their own attributes.
        QFile saved(dir.path() + "/a.bpmn");
        QVERIFY(saved.open(QIODevice::ReadOnly));
        const QByteArray xml = saved.readAll();
        QVERIFY(xml.contains("bioc:stroke=\"#e5534b\""));
        QVERIFY(xml.contains("xmlns:bioc") && xml.contains("color:border-color"));

        // From the other diagram, the project search finds it.
        QVERIFY(doc.open(dir.path() + "/b.bpmn"));
        QVERIFY(doc.diagram().find("label:review").isEmpty());
        project.refresh();
        const QVariantList found = project.search("label:review", doc.filePath());
        QCOMPARE(found.size(), 1);
        QCOMPARE(found.first().toMap().value("name").toString(), QString("a.bpmn"));
        QCOMPARE(found.first().toMap().value("count").toInt(), 1);

        // A note keeps its earlier states, and one can be brought back.
        QCOMPARE(project.versions("roles.md").size(), 1);
        QTest::qWait(20);
        write(dir.path() + "/roles.md", "second, longer");
        project.refresh();
        const QVariantList versions = project.versions("roles.md");
        QCOMPARE(versions.size(), 2);
        QVERIFY(project.restoreVersion("roles.md", versions.last().toMap().value("id").toString()));
        QFile note(dir.path() + "/roles.md");
        QVERIFY(note.open(QIODevice::ReadOnly));
        QCOMPARE(note.readAll(), QByteArray("first"));
        project.close();
    }

    void aFlowBentByHandKeepsItsPath()
    {
        Document doc;
        const QString a = doc.addNode("bpmn:task", 100, 100);
        const QString b = doc.addNode("bpmn:task", 500, 300);
        const QString flow = doc.connectNodes(a, b);
        const QVector<QPointF> before = doc.diagram().edge(flow)->points;
        QVERIFY(before.size() >= 3);
        // Take the first stretch that touches neither end, or the first.
        int index = before.size() >= 4 ? 1 : 0;
        const QPointF mid = (before[index] + before[index + 1]) / 2;
        const bool flat = std::abs(before[index].y() - before[index + 1].y()) < 0.5;
        doc.beginSegment(flow, index);
        doc.dragSegment(mid + (flat ? QPointF(0, 15) : QPointF(35, 0)), true);
        doc.endSegment();
        const Edge *e = doc.diagram().edge(flow);
        QCOMPARE(e->props.value("route").toString(), QString("manual"));
        QVERIFY(e->points != before);
        for (int i = 0; i + 1 < e->points.size(); ++i)
            QVERIFY(std::abs(e->points[i].x() - e->points[i + 1].x()) < 0.5 || std::abs(e->points[i].y() - e->points[i + 1].y()) < 0.5);
        const QVector<QPointF> bent = e->points;

        // Moving a shape a little keeps the bends; the ends follow.
        doc.setSelection({b});
        doc.beginMove();
        doc.moveBy(QPointF(0, 10));
        doc.endMove();
        e = doc.diagram().edge(flow);
        QCOMPARE(e->props.value("route").toString(), QString("manual"));
        QCOMPARE(e->points.size(), bent.size());
        const QRectF target = doc.diagram().node(b)->rect;
        QVERIFY(target.adjusted(-1, -1, 1, 1).contains(e->points.last()));

        // It survives the file, and can be handed back.
        QString error;
        Diagram again;
        QVERIFY(BpmnIO::load(BpmnIO::save(doc.diagram(), &error), again, &error));
        QCOMPARE(again.edge(flow)->props.value("route").toString(), QString("manual"));
        QCOMPARE(again.edge(flow)->points, e->points);
        doc.resetRoute(flow);
        QVERIFY(!doc.diagram().edge(flow)->props.contains("route"));
        doc.undo();
        QVERIFY(doc.diagram().edge(flow)->props.contains("route"));
        // Drawing everything afresh also lets go of it.
        doc.rerouteFlows();
        QVERIFY(!doc.diagram().edge(flow)->props.contains("route"));
    }

    void aLaneCanBeMadeTallerOnItsOwn()
    {
        Document doc;
        QVERIFY(doc.open(QFINDTESTDATA("../examples/bike-order.bpmn")));
        const QRectF sales = doc.diagram().node("Sales")->rect, workshop = doc.diagram().node("Workshop")->rect;
        const QRectF pool = doc.diagram().node("Shop")->rect, task = doc.diagram().node("Tune")->rect;
        doc.beginResize("Sales");
        doc.resizeLane("Sales", sales.height() + 80);
        QCOMPARE(doc.diagram().node("Sales")->rect.height(), sales.height() + 80);
        QCOMPARE(doc.diagram().node("Workshop")->rect.top(), workshop.top() + 80);
        QCOMPARE(doc.diagram().node("Workshop")->rect.height(), workshop.height());
        QCOMPARE(doc.diagram().node("Shop")->rect.height(), pool.height() + 80);
        QCOMPARE(doc.diagram().node("Tune")->rect.top(), task.top() + 80);
        // Never lower than its contents.
        doc.resizeLane("Sales", 10);
        QVERIFY(doc.diagram().node("Sales")->rect.bottom() >= doc.diagram().node("Check")->rect.bottom());
        doc.undo();
        QCOMPARE(doc.diagram().node("Sales")->rect, sales);
    }

    void aCollapsedSubProcessOpensUp()
    {
        Document doc;
        QVERIFY(doc.open(QFINDTESTDATA("../examples/bike-order.bpmn")));
        const Diagram &d = doc.diagram();
        QStringList errors;
        doc.applyOps(QJsonArray{
            QJsonObject{{"op", "add"}, {"id", "In1"}, {"type", "bpmn:startEvent"}, {"parent", "Build"}},
            QJsonObject{{"op", "add"}, {"id", "In2"}, {"type", "bpmn:task"}, {"name", "Mount wheels"}, {"parent", "Build"}},
            QJsonObject{{"op", "add"}, {"id", "In3"}, {"type", "bpmn:task"}, {"name", "Fit brakes"}, {"parent", "Build"}},
            QJsonObject{{"op", "add"}, {"id", "In4"}, {"type", "bpmn:endEvent"}, {"parent", "Build"}},
            QJsonObject{{"op", "connect"}, {"from", "In1"}, {"to", "In2"}},
            QJsonObject{{"op", "connect"}, {"from", "In2"}, {"to", "In3"}},
            QJsonObject{{"op", "connect"}, {"from", "In3"}, {"to", "In4"}}}, &errors);
        QVERIFY2(errors.isEmpty(), qPrintable(errors.join("; ")));
        const QStringList inside = d.descendants("Build");
        QCOMPARE(inside.size(), 4);
        // As a file without a drawing of the inside would arrive.
        doc.setCollapsed("Build", false);
        doc.setCollapsed("Build", true);
        for (const QString &id : inside) QVERIFY(d.node(id)->hidden());
        QVERIFY(d.node("Build")->rect.width() < 150);
        const double shipLeft = d.node("Ship")->rect.left();
        doc.setCollapsed("Build", false);
        const QRectF host = d.node("Build")->rect;
        for (const QString &id : inside) {
            QVERIFY(!d.node(id)->hidden());
            QVERIFY2(host.adjusted(-20, -20, 20, 20).contains(d.node(id)->rect), qPrintable(id));
        }
        // Nothing that was beside it ends up underneath it.
        for (const auto &n : d.nodes)
            if (!n.hidden() && !Types::isContainer(n.type) && n.id != "Build" && !inside.contains(n.id) && !Types::isArtifact(n.type))
                QVERIFY2(!host.intersects(n.rect), qPrintable(n.id));
        QVERIFY(d.node("Ship")->rect.left() >= shipLeft);
        QVERIFY(d.node("Workshop")->rect.contains(host));
        // Open in the file as well.
        QString error;
        Diagram again;
        QVERIFY(BpmnIO::load(BpmnIO::save(d, &error), again, &error));
        QVERIFY(!again.node(inside.first())->hidden());
        doc.setCollapsed("Build", true);
        for (const QString &id : inside) QVERIFY(d.node(id)->hidden());
        doc.undo();
        doc.undo();
        for (const QString &id : inside) QVERIFY(d.node(id)->hidden());
        // In flow order, left to right.
        doc.redo();
        QVERIFY(d.node("In1")->rect.right() < d.node("In2")->rect.left());
        QVERIFY(d.node("In3")->rect.right() < d.node("In4")->rect.left());
    }

    void decisionsAndTheirTablesSurviveADmnFile()
    {
        Document doc;
        QVERIFY(doc.open(QFINDTESTDATA("../examples/discount.dmn")));
        const Diagram &d = doc.diagram();
        QCOMPARE(d.nodes.size(), 6);
        QCOMPARE(d.edges.size(), 5);
        QCOMPARE(d.node("Loyalty")->props.value("expression").toString(), QString("score(customer.orders)"));
        const QVariantMap table = d.node("Discount")->props.value("table").toMap();
        QCOMPARE(table.value("hitPolicy").toString(), QString("FIRST"));
        QCOMPARE(table.value("inputs").toList().size(), 2);
        QCOMPARE(table.value("rules").toList().size(), 4);
        QCOMPARE(table.value("rules").toList().first().toList().value(1).toString(), QString(">= 1000"));
        // Laid out, since the file has no drawing.
        QVERIFY(!d.node("Discount")->rect.intersects(d.node("Loyalty")->rect));
        QCOMPARE(doc.saveSuffix(), QString("dmn"));

        // Change a cell, save as DMN, read it back.
        doc.select("Discount");
        QVariantMap changed = doc.selected().value("table").toMap();
        QVariantList rules = changed.value("rules").toList();
        QVariantList first = rules.first().toList();
        first[2] = "20";
        rules[0] = QVariant(first);
        changed["rules"] = rules;
        doc.setTable("Discount", changed);
        QTemporaryDir dir;
        QVERIFY(doc.saveAs(dir.path() + "/out.dmn"));
        Document again;
        QVERIFY(again.open(dir.path() + "/out.dmn"));
        const QVariantMap back = again.diagram().node("Discount")->props.value("table").toMap();
        QCOMPARE(back.value("rules").toList().first().toList().value(2).toString(), QString("20"));
        QCOMPARE(back.value("inputs").toList().first().toMap().value("typeRef").toString(), QString("string"));
        QCOMPARE(again.diagram().edges.size(), 5);
        QCOMPARE(again.diagram().edge("Req_4")->type, QString("dmn:knowledgeRequirement"));
        QCOMPARE(again.diagram().node("Discount")->rect, d.node("Discount")->rect);
        QCOMPARE(again.diagram().node("Discount")->props.value("notes").toString(), QString("How much a customer gets off the list price."));
        // A task does not fit into a DMN file.
        again.addNode("bpmn:task", 0, 0);
        QCOMPARE(again.saveSuffix(), QString("swim"));
        QVERIFY(!again.canSaveInPlace());
    }

    void aDmnFileFromAnotherToolKeepsWhatSwimlaneDoesNotModel()
    {
        QFile fixture(QFINDTESTDATA("fixtures/dish.dmn"));
        QVERIFY(fixture.open(QIODevice::ReadOnly));
        const QByteArray foreign = fixture.readAll();
        Diagram d;
        QString error;
        QVERIFY2(Files::read(foreign, d, &error), qPrintable(error));
        QCOMPARE(d.node("dish")->props.value("table").toMap().value("rules").toList().size(), 2);
        // Delete the first rule, as the table editor would.
        QVariantMap table = d.node("dish")->props.value("table").toMap();
        QVariantList rules = table.value("rules").toList(), meta = table.value("ruleMeta").toList();
        rules.removeFirst();
        meta.removeFirst();
        table["rules"] = rules;
        table["ruleMeta"] = meta;
        d.node("dish")->props["table"] = table;
        const QByteArray out = DmnIO::save(d, &error);
        QVERIFY2(!out.isEmpty(), qPrintable(error));
        for (const char *kept : {"<dmn:definitions", "exporter=\"Other Tool\"", "dmn:itemDefinition", "camunda:versionTag", "camunda:historyTimeToLive=\"P30D\"",
                                 "preferredOrientation=\"Rule-as-Row\"", "camunda:inputVariable=\"season\"", "expressionLanguage=\"feel\"",
                                 "dmn:inputValues", "id=\"rule-summer\"", "20151101/dmn.xsd"})
            QVERIFY2(out.contains(kept), kept);
        QVERIFY(!out.contains("rule-winter") && !out.contains("Hearty food"));
        // And it reads back the same.
        Diagram again;
        QVERIFY2(Files::read(out, again, &error), qPrintable(error));
        QCOMPARE(again.node("dish")->props.value("table").toMap().value("rules").toList().size(), 1);
        // A second trip neither grows nor shrinks it (spacing aside).
        const QByteArray twice = DmnIO::save(again, &error);
        QCOMPARE(twice.simplified().replace(" />", "/>").size(), out.simplified().replace(" />", "/>").size());
        QCOMPARE(twice.count("camunda:versionTag"), out.count("camunda:versionTag"));
    }

    void aCaseModelIsReadWithItsDrawing()
    {
        Document doc;
        QVERIFY(doc.open(QFINDTESTDATA("../examples/complaint.cmmn")));
        const Diagram &d = doc.diagram();
        QCOMPARE(d.node("Plan")->type, QString("cmmn:casePlan"));
        QCOMPARE(d.node("PI_repair")->type, QString("cmmn:stage"));
        QCOMPARE(d.node("PI_inspect")->parent, QString("PI_repair"));
        QCOMPARE(d.node("PI_inspect")->name, QString("Inspect the bike"));
        QCOMPARE(d.node("PI_record")->rect, QRectF(140, 170, 120, 80));
        QCOMPARE(d.node("PI_withdrawn")->type, QString("cmmn:userListener"));
        QCOMPARE(d.node("Entry_solved")->type, QString("cmmn:entryCriterion"));
        // The sentries become connectors.
        QCOMPARE(d.edges.size(), 2);
        QCOMPARE(d.edges.first().type, QString("cmmn:connector"));
        QCOMPARE(doc.saveSuffix(), QString("cmmn"));
        QVERIFY(doc.canSaveInPlace());
        // Written and read again, it is the same case.
        QTemporaryDir dir;
        doc.rename("PI_inspect", "Look at the bike");
        QVERIFY(doc.saveAs(dir.path() + "/out.cmmn"));
        Document again;
        QVERIFY(again.open(dir.path() + "/out.cmmn"));
        QCOMPARE(again.diagram().nodes.size(), d.nodes.size());
        QCOMPARE(again.diagram().edges.size(), 2);
        QCOMPARE(again.diagram().node("PI_inspect")->name, QString("Look at the bike"));
        QCOMPARE(again.diagram().node("PI_inspect")->parent, QString("PI_repair"));
        QCOMPARE(again.diagram().node("PI_inspect")->rect, d.node("PI_inspect")->rect);
        QCOMPARE(again.diagram().node("Entry_solved")->props.value("on").toString(), QString("PI_solved"));
        QFile written(dir.path() + "/out.cmmn");
        QVERIFY(written.open(QIODevice::ReadOnly));
        const QByteArray xml = written.readAll();
        QVERIFY(xml.contains("definitionRef=\"T_inspect\"") && xml.contains("sourceRef=\"PI_record\""));
        QVERIFY(xml.contains("<cmmn:standardEvent>complete</cmmn:standardEvent>"));
        // What stands in a stage moves with it.
        const QRectF inner = d.node("PI_inspect")->rect;
        doc.setSelection({"PI_repair"});
        doc.beginMove();
        doc.moveBy(QPointF(20, 10));
        doc.endMove();
        QCOMPARE(d.node("PI_inspect")->rect, inner.translated(20, 10));
    }

    void severalDiagramsStayOpenSideBySide()
    {
        QTemporaryDir dir;
        write(dir.path() + "/a.bpmn", kBare);
        write(dir.path() + "/b.bpmn", kBare);
        Document doc;
        QVERIFY(doc.openInTab(dir.path() + "/a.bpmn"));
        QCOMPARE(doc.tabs().size(), 1);
        const QString added = doc.addNode("bpmn:task", 900, 900);
        QVERIFY(doc.dirty());
        QVERIFY(doc.openInTab(dir.path() + "/b.bpmn"));
        QCOMPARE(doc.tabs().size(), 2);
        QCOMPARE(doc.currentTab(), 1);
        QVERIFY(!doc.dirty());
        QVERIFY(doc.anyDirty());
        QCOMPARE(doc.firstDirtyTab(), 0);
        QVERIFY(!doc.diagram().contains(added));
        // Back in the first one, the change and its undo are still there.
        doc.switchTab(0);
        QVERIFY(doc.diagram().contains(added));
        QVERIFY(doc.canUndo());
        doc.undo();
        QVERIFY(!doc.diagram().contains(added));
        // A file that is open comes to the front rather than opening twice.
        QVERIFY(doc.openInTab(dir.path() + "/b.bpmn"));
        QCOMPARE(doc.tabs().size(), 2);
        QCOMPARE(doc.currentTab(), 1);
        doc.newTab();
        QCOMPARE(doc.tabs().size(), 3);
        doc.newTab();
        QCOMPARE(doc.tabs().size(), 3);
        doc.closeTab(0);
        QCOMPARE(doc.tabs().size(), 2);
        QCOMPARE(doc.currentTab(), 1);
        doc.closeTab(1);
        QCOMPARE(doc.filePath(), dir.path() + "/b.bpmn");
        doc.closeTab(0);
        QCOMPARE(doc.tabs().size(), 1);
        QVERIFY(doc.empty());
    }

    void unsavedWorkComesBackAfterACrash()
    {
        QTemporaryDir dir;
        write(dir.path() + "/a.bpmn", kBare);
        const QString folder = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + "/recovery";
        QDir(folder).removeRecursively();
        QString added;
        {
            Document doc;
            QVERIFY(doc.open(dir.path() + "/a.bpmn"));
            doc.keepRecovery();
            QVERIFY(QDir(folder).entryList({"*.swim"}).isEmpty());
            added = doc.addNode("bpmn:task", 700, 700);
            doc.keepRecovery();
            const QStringList files = QDir(folder).entryList({"*.swim"});
            QCOMPARE(files.size(), 1);
            // This Swimlane is alive, so it is not offered its own copy.
            QVERIFY(doc.recoverable().isEmpty());
            // As if it had died: the copy stays, under a process that is gone.
            QVERIFY(QFile::copy(folder + "/" + files.first(), folder + "/999999999-1.swim"));
        }
        // An orderly exit removed its own copy; the orphan is still there.
        QCOMPARE(QDir(folder).entryList({"*.swim"}), QStringList({"999999999-1.swim"}));
        Document next;
        const QVariantList found = next.recoverable();
        QCOMPARE(found.size(), 1);
        QVERIFY(next.recover(found.first().toMap().value("id").toString()));
        QVERIFY(next.diagram().contains(added));
        QVERIFY(next.dirty());
        QCOMPARE(next.filePath(), dir.path() + "/a.bpmn");
        QVERIFY(next.recoverable().isEmpty());
    }

    void coloursFromOtherToolsJoinThePalette()
    {
        QFile example(QFINDTESTDATA("../examples/bike-order.bpmn"));
        QVERIFY(example.open(QIODevice::ReadOnly));
        QByteArray xml = example.readAll();
        QVERIFY(xml.contains("<bpmndi:BPMNShape "));
        const int at = xml.indexOf("<bpmndi:BPMNShape ");
        xml.insert(at + int(strlen("<bpmndi:BPMNShape ")), "bioc:stroke=\"#831311\" bioc:fill=\"#ffcdd2\" ");
        Diagram d;
        QString error;
        QVERIFY2(BpmnIO::load(xml, d, &error), qPrintable(error));
        int coloured = 0;
        for (const auto &n : d.nodes)
            if (d.colorOf(n.props) == QColor("#831311")) ++coloured;
        QCOMPARE(coloured, 1);
        QCOMPARE(d.colors().size(), 8);
        // In a project the colour joins the project's palette on opening.
        QTemporaryDir dir;
        write(dir.path() + "/x.bpmn", xml);
        Project project(false);
        QVERIFY(project.openFolder(dir.path()));
        QVERIFY(Palette::write(dir.path(), QVariantList{QVariantMap{{"id", "c1"}, {"name", "Mine"}, {"color", "#123456"}}}));
        Document doc;
        QVERIFY(doc.open(dir.path() + "/x.bpmn"));
        QCOMPARE(doc.colors().size(), 2);
        QVariantList shared;
        QVERIFY(Palette::read(dir.path(), &shared));
        QCOMPARE(shared.size(), 2);
        QVERIFY(!shared.last().toMap().contains("imported"));
        int stillColoured = 0;
        for (const auto &n : doc.diagram().nodes)
            if (doc.diagram().colorOf(n.props) == QColor("#831311")) ++stillColoured;
        QCOMPARE(stillColoured, 1);
        project.close();
    }

    void aDiagramIsWrittenUpForReaders()
    {
        Document doc;
        QVERIFY(doc.open(QFINDTESTDATA("../examples/discount.dmn")));
        doc.setProp("Discount", "notes", "Applies to **every** order.");
        doc.setProp("Discount", "data", "discount: number - in percent");
        doc.addLabel("Discount", "pricing");
        doc.setProp("Loyalty", "link", "loyalty.bpmn");
        const QString page = Docs::html(doc.diagram());
        QVERIFY(page.contains("<svg") && page.contains("<strong>every</strong>"));
        QVERIFY(page.contains("<span class=\"pill\">pricing</span>"));
        QVERIFY(page.contains("<td class=\"mono\">discount</td>") && page.contains("in percent"));
        QVERIFY(page.contains("th class=\"in\">Loyalty") && page.contains("&gt;= 1000"));
        QVERIFY(page.contains("href=\"loyalty.bpmn\""));
        // Markdown, with the picture as a file beside it.
        QTemporaryDir dir;
        QVERIFY(doc.exportTo(dir.path() + "/discount.md", false));
        QVERIFY(QFile::exists(dir.path() + "/discount.svg"));
        QFile written(dir.path() + "/discount.md");
        QVERIFY(written.open(QIODevice::ReadOnly));
        const QByteArray text = written.readAll();
        QVERIFY(text.contains("![Bike discount](discount.svg)") && text.contains("| FIRST | Loyalty | Order total | Discount in % |"));
    }

    void theAssistantCanWriteOtherFilesOfTheProject()
    {
        QTemporaryDir dir;
        write(dir.path() + "/a.bpmn", kBare);
        write(dir.path() + "/b.bpmn", kBare);
        Project project(false);
        QVERIFY(project.openFolder(dir.path()));
        Document doc;
        QVERIFY(doc.open(dir.path() + "/a.bpmn"));
        Assistant assistant(&doc);
        assistant.setProject(&project);
        const int before = doc.diagram().nodes.size();
        const QString note = assistant.applyReply(QJsonArray{
            QJsonObject{{"op", "add"}, {"id", "Here"}, {"type", "bpmn:task"}, {"name", "In the open one"}},
            QJsonObject{{"op", "add"}, {"id", "There"}, {"type", "bpmn:task"}, {"name", "In the other one"}, {"file", "b.bpmn"}},
            QJsonObject{{"op", "add"}, {"id", "D1"}, {"type", "dmn:decision"}, {"name", "Approve?"}, {"file", "rules/approve.dmn"}},
            QJsonObject{{"op", "note"}, {"file", "notes/why.md"}, {"text", "# Why\n\nBecause."}},
            QJsonObject{{"op", "note"}, {"file", "../outside.md"}, {"text", "no"}},
            QJsonObject{{"op", "note"}, {"file", ".swimlane/palette.json"}, {"text", "no"}}});
        QCOMPARE(doc.diagram().nodes.size(), before + 1);
        QVERIFY(doc.diagram().contains("Here"));
        Diagram other;
        QString error;
        QVERIFY(Files::load(dir.path() + "/b.bpmn", other, &error));
        QVERIFY(other.contains("There"));
        QVERIFY(Files::load(dir.path() + "/rules/approve.dmn", other, &error));
        QCOMPARE(other.node("D1")->name, QString("Approve?"));
        QFile why(dir.path() + "/notes/why.md");
        QVERIFY(why.open(QIODevice::ReadOnly));
        QVERIFY(why.readAll().startsWith("# Why"));
        QVERIFY(!QFile::exists(QFileInfo(dir.path()).absolutePath() + "/outside.md"));
        QVERIFY(!QFile::exists(dir.path() + "/.swimlane/palette.json"));
        QVERIFY2(note.count("left alone") == 2, qPrintable(note));
        // The other diagram can be put back from its versions.
        QVERIFY(History::versions(dir.path() + "/b.bpmn").size() >= 2);
        // The conversation is there again for this project.
        Assistant next(&doc);
        next.setProject(&project);
        QVERIFY(next.messages().isEmpty());
        project.close();
    }

    void shapesLineUpAndLanesSwapPlaces()
    {
        Document doc;
        const QString a = doc.addNode("bpmn:task", 100, 100);
        const QString b = doc.addNode("bpmn:task", 330, 140);
        const QString c = doc.addNode("bpmn:task", 800, 90);
        doc.setSelection({a, b, c});
        doc.align("top");
        QCOMPARE(doc.diagram().node(b)->rect.top(), doc.diagram().node(a)->rect.top());
        QCOMPARE(doc.diagram().node(c)->rect.top(), doc.diagram().node(a)->rect.top());
        doc.align("spreadH");
        const double gap1 = doc.diagram().node(b)->rect.left() - doc.diagram().node(a)->rect.right();
        const double gap2 = doc.diagram().node(c)->rect.left() - doc.diagram().node(b)->rect.right();
        QVERIFY(std::abs(gap1 - gap2) < 0.01);
        doc.undo();
        doc.undo();
        QVERIFY(doc.diagram().node(b)->rect.top() != doc.diagram().node(a)->rect.top());

        Document shop;
        QVERIFY(shop.open(QFINDTESTDATA("../examples/bike-order.bpmn")));
        const QRectF sales = shop.diagram().node("Sales")->rect, workshop = shop.diagram().node("Workshop")->rect;
        const QRectF task = shop.diagram().node("Tune")->rect;
        shop.moveLane("Sales", 1);
        QCOMPARE(shop.diagram().node("Workshop")->rect.top(), sales.top());
        QCOMPARE(shop.diagram().node("Sales")->rect.top(), sales.top() + workshop.height());
        QCOMPARE(shop.diagram().node("Sales")->rect.height(), sales.height());
        QCOMPARE(shop.diagram().node("Tune")->rect.top(), task.top() - sales.height());
        QVERIFY(shop.diagram().node("Workshop")->rect.contains(shop.diagram().node("Tune")->rect));
        // At the end of the pool there is nowhere further to go.
        const QRectF now = shop.diagram().node("Sales")->rect;
        shop.moveLane("Sales", 1);
        QCOMPARE(shop.diagram().node("Sales")->rect, now);
    }

    void aDecisionTableCanBeTriedOut()
    {
        Document doc;
        QVERIFY(doc.open(QFINDTESTDATA("../examples/discount.dmn")));
        const QVariantMap table = doc.diagram().node("Discount")->props.value("table").toMap();
        // FIRST: gold with a large order hits the first rule only.
        QVariantMap result = doc.tryTable(table, {"gold", "1500"});
        QCOMPARE(result.value("matches").toList(), QVariantList({0}));
        QCOMPARE(result.value("outputs").toList().first().toList(), QVariantList({"15"}));
        result = doc.tryTable(table, {"\"gold\"", "200"});
        QCOMPARE(result.value("matches").toList(), QVariantList({1}));
        result = doc.tryTable(table, {"silver", "2500"});
        QCOMPARE(result.value("matches").toList(), QVariantList({2}));
        result = doc.tryTable(table, {"silver", "10"});
        QCOMPARE(result.value("outputs").toList().first().toList(), QVariantList({"0"}));
        // Ranges, lists, negation; and UNIQUE with two hits is a conflict.
        const QVariantMap other{{"hitPolicy", "UNIQUE"}, {"inputs", QVariantList{QVariantMap{{"label", "Age"}}, QVariantMap{{"label", "Kind"}}}},
                                {"outputs", QVariantList{QVariantMap{{"label", "Fee"}}}},
                                {"rules", QVariantList{QVariantList{"[18..65)", "\"a\", \"b\"", "10"}, QVariantList{"not(< 65)", "", "5"},
                                                       QVariantList{">= 18", "\"b\"", "7"}, QVariantList{"date(\"2026-01-01\")", "", "1"}}}};
        result = doc.tryTable(other, {"30", "a"});
        QCOMPARE(result.value("matches").toList(), QVariantList({0}));
        QVERIFY(!result.value("conflict").toBool());
        QCOMPARE(result.value("unclear").toList(), QVariantList({3}));
        result = doc.tryTable(other, {"65", "a"});
        QCOMPARE(result.value("matches").toList(), QVariantList({1}));
        result = doc.tryTable(other, {"40", "b"});
        QCOMPARE(result.value("matches").toList(), QVariantList({0, 2}));
        QVERIFY(result.value("conflict").toBool());
    }

    void themeFallsBack()
    {
        QTemporaryDir dir;
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QString("#FFD60A"));
        QCOMPARE(theme.accentForeground(), QString("black"));
    }

    void themeReadsAccent()
    {
        QTemporaryDir dir;
        QDir(dir.path()).mkpath("theme");
        write(dir.path() + "/theme/colors.toml", "accent = \"#112233\"\n");
        Theme theme(dir.path());
        QCOMPARE(theme.accent(), QString("#112233"));
        QCOMPARE(theme.accentForeground(), QString("white"));
    }

    void translatorFallsBackToEnglish()
    {
        QTemporaryDir dir;
        Translator translator(dir.path() + "/language", dir.path());
        QCOMPARE(translator.language(), QString("en"));
        QVERIFY(translator.translate("Main", "Save").isNull());
    }

    void germanCatalogCoversTheInterface()
    {
        QTemporaryDir dir;
        write(dir.path() + "/language", "de\n");
        Translator translator(dir.path() + "/language", QString(SRCDIR) + "/../src/i18n");
        QCOMPARE(translator.language(), QString("de"));
        QCOMPARE(translator.translate("Main", "Save"), QString("Speichern"));
        QCOMPARE(translator.translate("Types", "User task"), QString("Benutzeraufgabe"));
        QCOMPARE(translator.translate("Main", "%n elements selected", nullptr, 1), QString("%n Element ausgewählt"));
        QCOMPARE(translator.translate("Main", "%n elements selected", nullptr, 3), QString("%n Elemente ausgewählt"));
    }

private:
    struct Stretch { bool horizontal; double c, lo, hi; };
    static QVector<Stretch> stretches(const Edge &e)
    {
        QVector<Stretch> out;
        for (int i = 0; i + 1 < e.points.size(); ++i) {
            const QPointF a = e.points[i], b = e.points[i + 1];
            const bool h = qAbs(a.y() - b.y()) < 0.5, v = qAbs(a.x() - b.x()) < 0.5;
            if (h == v) continue;
            out.append({h, h ? a.y() : a.x(), h ? qMin(a.x(), b.x()) : qMin(a.y(), b.y()), h ? qMax(a.x(), b.x()) : qMax(a.y(), b.y())});
        }
        return out;
    }
    // Pairs of flows that lie on top of each other without having their
    // start or their end in common.
    static QStringList sharedLines(const Diagram &d)
    {
        QStringList pairs;
        for (int i = 0; i < d.edges.size(); ++i)
            for (int k = i + 1; k < d.edges.size(); ++k) {
                const Edge &a = d.edges[i], &b = d.edges[k];
                if (a.source == b.source || a.target == b.target || a.type == "bpmn:association" || b.type == "bpmn:association")
                    continue;
                for (const auto &s : stretches(a))
                    for (const auto &t : stretches(b))
                        if (s.horizontal == t.horizontal && qAbs(s.c - t.c) < 3 && qMin(s.hi, t.hi) - qMax(s.lo, t.lo) > 2
                            && !pairs.contains(a.id + "/" + b.id))
                            pairs << a.id + "/" + b.id;
            }
        return pairs;
    }
    // Flows that run right beside the border of a pool or lane for a while.
    static QStringList flowsAlongBorders(const Diagram &d)
    {
        QStringList hits;
        for (const auto &e : d.edges) {
            const QVector<Stretch> parts = stretches(e);
            for (int i = 1; i + 1 < parts.size(); ++i) {
                const Stretch &s = parts[i];
                for (const auto &n : d.nodes) {
                    if (!Types::isContainer(n.type) || s.hi - s.lo < 14)
                        continue;
                    const QRectF r = n.rect;
                    const bool close = s.horizontal
                        ? (qAbs(s.c - r.top()) < 8 || qAbs(s.c - r.bottom()) < 8) && qMin(s.hi, r.right()) - qMax(s.lo, r.left()) > 4
                        : (qAbs(s.c - r.left()) < 8 || qAbs(s.c - r.right()) < 8) && qMin(s.hi, r.bottom()) - qMax(s.lo, r.top()) > 4;
                    if (close && !hits.contains(e.id + " along " + n.id))
                        hits << e.id + " along " + n.id;
                }
            }
        }
        return hits;
    }
    static QStringList flowsThroughShapes(const Diagram &d)
    {
        QStringList hits;
        for (const auto &e : d.edges)
            for (const auto &s : stretches(e))
                for (const auto &n : d.nodes) {
                    if (Types::isContainer(n.type) || n.id == e.source || n.id == e.target || e.type == "bpmn:association")
                        continue;
                    const QRectF r = n.rect.adjusted(1, 1, -1, -1);
                    const bool hit = s.horizontal ? s.c > r.top() && s.c < r.bottom() && s.lo < r.right() && s.hi > r.left()
                                                  : s.c > r.left() && s.c < r.right() && s.lo < r.bottom() && s.hi > r.top();
                    if (hit && !hits.contains(e.id + " through " + n.id))
                        hits << e.id + " through " + n.id;
                }
        return hits;
    }

    static void write(const QString &path, const QByteArray &contents)
    {
        QFile file(path);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write(contents);
    }
};

QTEST_MAIN(SwimlaneTests)
#include "swimlane_tests.moc"
