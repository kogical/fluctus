// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Exposes Fluctus::Mpris to the dock's QML as MprisModel and MprisPlayer (for its enums). The
// types are registered in the applet's own QML module, so each applet that embeds the library
// gets its own copy and no shared URI can clash inside plasmashell.
#pragma once

#include "FluctusMpris/MprisModel.hpp"
#include "FluctusMpris/MprisPlayer.hpp"

#include <QtQml/qqmlregistration.h>

namespace fluctus::backend {

struct MprisModelForeign {
    Q_GADGET
    QML_FOREIGN(fluctus::mpris::MprisModel)
    QML_NAMED_ELEMENT(MprisModel)
};

struct MprisPlayerForeign {
    Q_GADGET
    QML_FOREIGN(fluctus::mpris::MprisPlayer)
    QML_NAMED_ELEMENT(MprisPlayer)
    QML_UNCREATABLE("Players come from MprisModel")
};

} // namespace fluctus::backend
