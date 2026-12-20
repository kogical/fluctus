# SPDX-FileCopyrightText: 2026 Kogical
# SPDX-License-Identifier: GPL-3.0-or-later
#
# Desktop Effects settings page for Fluctus Particles.

set(kwin_fluctusparticles_config_SOURCES
    particlesconfig.hpp
    particlesconfig.cpp
)
kconfig_add_kcfg_files(kwin_fluctusparticles_config_SOURCES ../src/fluctusparticlesconfig.kcfgc)

add_library(kwin_fluctusparticles_config MODULE ${kwin_fluctusparticles_config_SOURCES})
set_target_properties(kwin_fluctusparticles_config PROPERTIES AUTOMOC ON)
target_link_libraries(kwin_fluctusparticles_config PRIVATE
    Fluctus::ParticlesProtocol
    fluctus_warnings
    Qt6::DBus
    Qt6::Widgets
    KF6::ConfigWidgets
    KF6::CoreAddons
    KF6::I18n
    KF6::KCMUtils
    KF6::WidgetsAddons
)
fluctus_allow_sanitizer_undefs(kwin_fluctusparticles_config)
install(TARGETS kwin_fluctusparticles_config DESTINATION ${KDE_INSTALL_PLUGINDIR}/kwin/effects/configs)
