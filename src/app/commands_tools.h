/****************************************************************************
** Copyright (c) 2016, Fougue SAS <https://www.fougue.pro>
** SPDX-License-Identifier: BSD-2-Clause
****************************************************************************/

#pragma once

#include "commands_api.h"

namespace Mayo {

class CommandSaveViewImage : public Command {
public:
    explicit CommandSaveViewImage(IAppContext* context);
    void execute() override;
    bool getEnabledStatus() const override;

    static constexpr std::string_view Name = "save-view-image";
};

class CommandInspectXde : public Command {
public:
    explicit CommandInspectXde(IAppContext* context);
    void execute() override;
    bool getEnabledStatus() const override;

    static constexpr std::string_view Name = "inspect-xde";
};

class CommandEditOptions : public Command {
public:
    explicit CommandEditOptions(IAppContext* context);
    void execute() override;

    static constexpr std::string_view Name = "edit-options";
};

class CommandMassProperties : public Command {
public:
    explicit CommandMassProperties(IAppContext* context);
    void execute() override;
    bool getEnabledStatus() const override;

    static constexpr std::string_view Name = "mass-properties";
};

class CommandInterferenceDetection : public Command {
public:
    explicit CommandInterferenceDetection(IAppContext* context);
    void execute() override;
    bool getEnabledStatus() const override;

    static constexpr std::string_view Name = "interference-detection";
};

class CommandOpenInSolidWorks : public Command {
public:
    explicit CommandOpenInSolidWorks(IAppContext* context);
    void execute() override;
    bool getEnabledStatus() const override;

    static constexpr std::string_view Name = "open-in-solidworks";
};

class CommandSendToBambuStudio : public Command {
public:
    explicit CommandSendToBambuStudio(IAppContext* context);
    void execute() override;
    bool getEnabledStatus() const override;

    static constexpr std::string_view Name = "send-to-bambu-studio";
};

class CommandCopyCleanScreenshot : public Command {
public:
    explicit CommandCopyCleanScreenshot(IAppContext* context);
    void execute() override;
    bool getEnabledStatus() const override;

    static constexpr std::string_view Name = "copy-clean-screenshot";
};

} // namespace Mayo
