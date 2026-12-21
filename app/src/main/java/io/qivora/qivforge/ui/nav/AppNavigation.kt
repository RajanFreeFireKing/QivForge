package io.qivora.qivforge.ui.nav

import androidx.compose.runtime.*
import io.qivora.qivforge.mapeditor.MapEditorScreen
import io.qivora.qivforge.project.ProjectMetadata
import io.qivora.qivforge.theme.ThemeScreen
import io.qivora.qivforge.ui.hub.ProjectHubScreen
import io.qivora.qivforge.ui.settings.SettingsScreen

sealed class Destination {
    object MapEditor : Destination()
    object Hub : Destination()
    object Theme : Destination()
    object Settings : Destination()
    data class Workspace(val project: ProjectMetadata) : Destination()
}

@Composable
fun AppNavigation() {
    var currentScreen by remember { mutableStateOf<Destination>(Destination.MapEditor) }
    var settingsOrigin by remember { mutableStateOf<Destination>(Destination.MapEditor) }

    when (val dest = currentScreen) {
        is Destination.MapEditor -> {
            MapEditorScreen(
                onOpenHub = { currentScreen = Destination.Hub },
                onOpenSettings = {
                    settingsOrigin = Destination.MapEditor
                    currentScreen = Destination.Settings
                }
            )
        }
        is Destination.Hub -> {
            ProjectHubScreen(
                onOpenProject = { proj -> currentScreen = Destination.Workspace(proj) },
                onOpenTheme = { currentScreen = Destination.Theme },
                onOpenSettings = {
                    settingsOrigin = Destination.Hub
                    currentScreen = Destination.Settings
                },
                onOpenMapEditor = { currentScreen = Destination.MapEditor }
            )
        }
        is Destination.Theme -> {
            ThemeScreen(onBack = { currentScreen = Destination.Hub })
        }
        is Destination.Settings -> {
            SettingsScreen(
                onBack = { currentScreen = settingsOrigin },
                onNavigateTheme = { currentScreen = Destination.Theme }
            )
        }
        is Destination.Workspace -> {
            io.qivora.qivforge.ui.editor.EditorWorkspaceScreen(
                project = dest.project,
                onBackToHub = { currentScreen = Destination.Hub }
            )
        }
    }
}
