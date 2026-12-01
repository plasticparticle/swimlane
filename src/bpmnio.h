#pragma once

#include <QByteArray>
#include <QString>

#include "model.h"

// BPMN 2.0 XML in and out. Whatever the modeler does not understand
// (extension elements, documentation, expressions, vendor attributes) is kept
// as raw XML on the element it belongs to and written back unchanged, so a
// file from Camunda or Signavio survives a round trip.
namespace BpmnIO {
bool load(const QByteArray &xml, Diagram &diagram, QString *error);
QByteArray save(const Diagram &diagram, QString *error);
}
