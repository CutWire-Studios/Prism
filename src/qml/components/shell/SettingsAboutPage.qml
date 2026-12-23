import QtQuick
import Prism

SettingsPage {
    id: page

    pageId: "about"
    title: qsTr("About")

    SettingsRow {
        title: qsTr("Prism")
        description: qsTr("Version %1 (%2 channel)").arg(Updates.currentVersion).arg(Updates.channel)
        keywords: "update version release newer channel nightly stable"
        query: page.query
    }

    SettingsGroupHeader {
        text: qsTr("Updates")
        query: page.query
    }

    SettingsRow {
        title: qsTr("Check for updates automatically")
        description: qsTr("Once a day, check whether a newer Prism has been released.")
        keywords: "update version release newer"
        query: page.query

        ThemedSwitch {
            checked: Updates.enabled
            onToggled: Updates.enabled = checked
        }
    }

    SettingsRow {
        title: qsTr("Check for updates")
        description: Updates.status
        keywords: "update version release newer download"
        query: page.query

        ThemedButton {
            variant: "secondary"
            glyph: Theme.icons.refresh
            text: Updates.checking ? qsTr("Checking…")
                  : Updates.downloading ? qsTr("Downloading…")
                  : qsTr("Check now")
            enabled: !Updates.checking && !Updates.downloading && !Updates.preparing
            onClicked: Updates.checkNow()
        }
    }

    SettingsGroupHeader {
        text: qsTr("Diagnostics")
        query: page.query
    }

    SettingsRow {
        title: qsTr("Copy diagnostics")
        description: qsTr("Version, system, GPU and the recent log, to paste into a bug report. Tokens and pairing codes are left out.")
        keywords: "diagnostics log bug report support crash copy clipboard troubleshoot"
        query: page.query

        ThemedButton {
            variant: "secondary"
            glyph: Theme.icons.copy
            text: qsTr("Copy")
            onClicked: Diagnostics.copyReport()
                       ? Toasts.success(qsTr("Diagnostics copied to the clipboard."))
                       : Toasts.error(qsTr("Could not reach the clipboard."))
        }
    }

    SettingsRow {
        title: qsTr("Log file")
        description: Diagnostics.hasLogFile ? Diagnostics.logFilePath
                                            : qsTr("Prism could not open a log file, so it is only logging to the terminal.")
        keywords: "diagnostics log file folder crash troubleshoot"
        query: page.query

        ThemedButton {
            variant: "secondary"
            glyph: Theme.icons.folder
            text: qsTr("Show folder")
            enabled: Diagnostics.hasLogFile
            onClicked: Diagnostics.revealLogFile()
        }
    }

    SettingsRow {
        title: qsTr("About Prism")
        description: qsTr("Open-source video editor by CutWire Studios.")
        keywords: "license credits version"
        query: page.query
    }
}
