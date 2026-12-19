// SPDX-FileCopyrightText: 2026 Kogical
// SPDX-License-Identifier: Apache-2.0
//
// Exposes Fluctus::Mpris's MprisPlayer (for its enums) and the sources model, both built outside
// the applet target, to Fluctus Media's QML. Registered in the applet's own QML module, so no
// shared URI can clash inside plasmashell (see dock/src/backend/MprisTypes.hpp).
#pragma once

#include "backend/MediaSources.hpp"

#include "FluctusMpris/MprisPlayer.hpp"

#include <QtQml/qqmlregistration.h>

namespace fluctus::media::backend {

struct MprisPlayerForeign {
    Q_GADGET
    QML_FOREIGN(fluctus::mpris::MprisPlayer)
    QML_NAMED_ELEMENT(MprisPlayer)
    QML_UNCREATABLE("Players come from the sources model")
};

struct MediaSourcesForeign {
    Q_GADGET
    QML_FOREIGN(fluctus::media::backend::MediaSources)
    QML_NAMED_ELEMENT(MediaSources)
    QML_UNCREATABLE("Provided by the applet")
};

} // namespace fluctus::media::backend
