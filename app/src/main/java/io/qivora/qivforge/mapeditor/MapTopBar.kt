package io.qivora.qivforge.mapeditor

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp

@Composable
fun MapTopBar(
    sceneTabs: List<SceneTabWorkspace>,
    activeSceneTabId: String,
    isDirty: Boolean,
    toolMode: MapToolMode,
    isPreviewPlaying: Boolean,
    canUndo: Boolean,
    canRedo: Boolean,
    visualSettings: MapVisualSettingsUi,
    lowPolyPreview: Boolean,
    lowRamSafeMode: Boolean,
    leftDockOpen: Boolean,
    rightDockOpen: Boolean,
    onToggleLeftDock: () -> Unit,
    onToggleRightDock: () -> Unit,
    onSelectSceneTab: (String) -> Unit,
    onAddSceneTab: () -> Unit,
    onCloseSceneTab: (String) -> Unit,
    onTogglePreview: () -> Unit,
    onSelectToolMode: (MapToolMode) -> Unit,
    onUndo: () -> Unit,
    onRedo: () -> Unit,
    onToggleGridSnap: () -> Unit,
    onToggleCollisionHeatmap: () -> Unit,
    onToggleRuler: () -> Unit,
    onToggleWireframe: () -> Unit,
    onToggleLowPoly: () -> Unit,
    onToggleLowRam: () -> Unit,
    onOpenHeightmapModal: () -> Unit,
    onOpenJsonModal: () -> Unit,
    onOpenExportModal: () -> Unit,
    onFocusIslandOverview: () -> Unit,
    onOpenHub: () -> Unit,
    onOpenSettings: () -> Unit
) {
    var menuExpanded by remember { mutableStateOf(false) }

    Column(
        modifier = Modifier
            .fillMaxWidth()
            .background(GodotHudColors.CharcoalBg)
            .border(1.dp, GodotHudColors.BorderSubtle)
    ) {
        // Row 1: Godot-style Main Bar (Menu + Scene Tabs + Quick Play/Export + Dock Toggles)
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .height(42.dp)
                .horizontalScroll(rememberScrollState())
                .padding(horizontal = 6.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(5.dp)
        ) {
            // Scene Menu Dropdown
            Box {
                HudIconToggle(
                    icon = Icons.Default.Menu,
                    label = "Menu",
                    active = menuExpanded,
                    onClick = { menuExpanded = true }
                )
                DropdownMenu(
                    expanded = menuExpanded,
                    onDismissRequest = { menuExpanded = false },
                    modifier = Modifier.background(GodotHudColors.CharcoalSurface)
                ) {
                    DropdownMenuItem(
                        text = { Text("Import 23399.png Heightmap", color = GodotHudColors.TextPrimary, fontSize = 12.sp) },
                        leadingIcon = { Icon(Icons.Default.Landscape, null, tint = GodotHudColors.CyanGlow) },
                        onClick = { menuExpanded = false; onOpenHeightmapModal() }
                    )
                    DropdownMenuItem(
                        text = { Text("Save / Load Layout JSON", color = GodotHudColors.TextPrimary, fontSize = 12.sp) },
                        leadingIcon = { Icon(Icons.Default.Save, null, tint = GodotHudColors.BlueAccent) },
                        onClick = { menuExpanded = false; onOpenJsonModal() }
                    )
                    DropdownMenuItem(
                        text = { Text("Export Scene (.GLB / .OBJ)", color = GodotHudColors.TextPrimary, fontSize = 12.sp) },
                        leadingIcon = { Icon(Icons.Default.Download, null, tint = GodotHudColors.SuccessGreen) },
                        onClick = { menuExpanded = false; onOpenExportModal() }
                    )
                    HorizontalDivider(color = GodotHudColors.BorderSubtle)
                    DropdownMenuItem(
                        text = { Text("Focus Full 2450m Island", color = GodotHudColors.TextPrimary, fontSize = 12.sp) },
                        leadingIcon = { Icon(Icons.Default.CenterFocusStrong, null, tint = GodotHudColors.CyanGlow) },
                        onClick = { menuExpanded = false; onFocusIslandOverview() }
                    )
                    DropdownMenuItem(
                        text = {
                            Text(
                                if (lowPolyPreview) "Low-Poly Preview: ON" else "Low-Poly Preview: OFF",
                                color = GodotHudColors.TextPrimary,
                                fontSize = 12.sp
                            )
                        },
                        leadingIcon = { Icon(Icons.Default.Speed, null, tint = if (lowPolyPreview) GodotHudColors.CyanGlow else GodotHudColors.TextMuted) },
                        onClick = { menuExpanded = false; onToggleLowPoly() }
                    )
                    DropdownMenuItem(
                        text = {
                            Text(
                                if (lowRamSafeMode) "Safe Low-RAM: ON" else "Safe Low-RAM: OFF",
                                color = GodotHudColors.TextPrimary,
                                fontSize = 12.sp
                            )
                        },
                        leadingIcon = { Icon(Icons.Default.Memory, null, tint = if (lowRamSafeMode) GodotHudColors.WarningAmber else GodotHudColors.TextMuted) },
                        onClick = { menuExpanded = false; onToggleLowRam() }
                    )
                    HorizontalDivider(color = GodotHudColors.BorderSubtle)
                    DropdownMenuItem(
                        text = { Text("Project Hub", color = GodotHudColors.TextPrimary, fontSize = 12.sp) },
                        leadingIcon = { Icon(Icons.Default.Apps, null, tint = GodotHudColors.TextMuted) },
                        onClick = { menuExpanded = false; onOpenHub() }
                    )
                    DropdownMenuItem(
                        text = { Text("Engine Settings", color = GodotHudColors.TextPrimary, fontSize = 12.sp) },
                        leadingIcon = { Icon(Icons.Default.Settings, null, tint = GodotHudColors.TextMuted) },
                        onClick = { menuExpanded = false; onOpenSettings() }
                    )
                }
            }

            HudIconToggle(
                icon = Icons.Default.AccountTree,
                label = "Tree",
                active = leftDockOpen,
                onClick = onToggleLeftDock
            )

            // Scene Tabs Row
            sceneTabs.forEach { tab ->
                val selected = tab.id == activeSceneTabId
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(4.dp),
                    modifier = Modifier
                        .height(28.dp)
                        .clip(RoundedCornerShape(6.dp))
                        .background(if (selected) GodotHudColors.CharcoalElevated else GodotHudColors.CharcoalSurface)
                        .border(
                            width = 1.dp,
                            color = if (selected) GodotHudColors.CyanGlow.copy(alpha = 0.75f) else GodotHudColors.BorderSubtle,
                            shape = RoundedCornerShape(6.dp)
                        )
                        .clickable { onSelectSceneTab(tab.id) }
                        .padding(horizontal = 8.dp)
                ) {
                    if (selected && isDirty) {
                        Box(
                            modifier = Modifier
                                .size(6.dp)
                                .clip(CircleShape)
                                .background(GodotHudColors.WarningAmber)
                        )
                    }
                    Text(
                        text = tab.title,
                        color = if (selected) GodotHudColors.CyanGlow else GodotHudColors.TextMuted,
                        fontSize = 11.sp,
                        fontWeight = if (selected) FontWeight.SemiBold else FontWeight.Normal,
                        maxLines = 1
                    )
                    if (sceneTabs.size > 1) {
                        Icon(
                            Icons.Default.Close,
                            contentDescription = "Close Tab",
                            tint = GodotHudColors.TextMuted,
                            modifier = Modifier
                                .size(13.dp)
                                .clickable { onCloseSceneTab(tab.id) }
                        )
                    }
                }
            }

            // New Scene Tab button
            IconButton(
                onClick = onAddSceneTab,
                modifier = Modifier
                    .size(26.dp)
                    .clip(RoundedCornerShape(6.dp))
                    .background(GodotHudColors.CharcoalSurface)
                    .border(1.dp, GodotHudColors.BorderSubtle, RoundedCornerShape(6.dp))
            ) {
                Icon(Icons.Default.Add, contentDescription = "Add Scene Tab", tint = GodotHudColors.TextMuted, modifier = Modifier.size(14.dp))
            }

            Spacer(Modifier.width(4.dp))

            // Play / Scene Preview Button
            Button(
                onClick = onTogglePreview,
                colors = ButtonDefaults.buttonColors(
                    containerColor = if (isPreviewPlaying) GodotHudColors.DangerRed else GodotHudColors.CyanGlow
                ),
                contentPadding = PaddingValues(horizontal = 10.dp, vertical = 0.dp),
                shape = RoundedCornerShape(6.dp),
                modifier = Modifier.height(28.dp)
            ) {
                Icon(
                    if (isPreviewPlaying) Icons.Default.Stop else Icons.Default.PlayArrow,
                    contentDescription = null,
                    tint = Color.Black,
                    modifier = Modifier.size(15.dp)
                )
                Spacer(Modifier.width(3.dp))
                Text(
                    text = if (isPreviewPlaying) "Exit" else "Play",
                    color = Color.Black,
                    fontSize = 11.sp,
                    fontWeight = FontWeight.Bold
                )
            }

            HudIconToggle(
                icon = Icons.Default.Tune,
                label = "Insp",
                active = rightDockOpen,
                onClick = onToggleRightDock
            )
        }

        HorizontalDivider(color = GodotHudColors.BorderSubtle)

        // Row 2: Godot 3D Viewport Toolbar (Gizmo Select/Move/Rotate/Scale + Undo/Redo + Snap + Heatmap + Ruler + Wireframe)
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .height(38.dp)
                .background(GodotHudColors.CharcoalSurface)
                .horizontalScroll(rememberScrollState())
                .padding(horizontal = 6.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(4.dp)
        ) {
            HudGizmoButton(
                icon = Icons.Default.NearMe,
                label = "Select",
                active = toolMode == MapToolMode.SELECT,
                onClick = { onSelectToolMode(MapToolMode.SELECT) }
            )
            HudGizmoButton(
                icon = Icons.Default.OpenWith,
                label = "Move",
                active = toolMode == MapToolMode.MOVE,
                onClick = { onSelectToolMode(MapToolMode.MOVE) }
            )
            HudGizmoButton(
                icon = Icons.Default.RotateRight,
                label = "Rotate",
                active = toolMode == MapToolMode.ROTATE,
                onClick = { onSelectToolMode(MapToolMode.ROTATE) }
            )
            HudGizmoButton(
                icon = Icons.Default.AspectRatio,
                label = "Scale",
                active = toolMode == MapToolMode.SCALE,
                onClick = { onSelectToolMode(MapToolMode.SCALE) }
            )

            Box(
                modifier = Modifier
                    .padding(horizontal = 2.dp)
                    .width(1.dp)
                    .height(20.dp)
                    .background(GodotHudColors.BorderSubtle)
            )

            // Undo / Redo
            IconButton(
                onClick = onUndo,
                enabled = canUndo,
                modifier = Modifier.size(28.dp)
            ) {
                Icon(
                    Icons.Default.Undo,
                    contentDescription = "Undo",
                    tint = if (canUndo) GodotHudColors.TextPrimary else GodotHudColors.TextMuted.copy(alpha = 0.35f),
                    modifier = Modifier.size(16.dp)
                )
            }
            IconButton(
                onClick = onRedo,
                enabled = canRedo,
                modifier = Modifier.size(28.dp)
            ) {
                Icon(
                    Icons.Default.Redo,
                    contentDescription = "Redo",
                    tint = if (canRedo) GodotHudColors.TextPrimary else GodotHudColors.TextMuted.copy(alpha = 0.35f),
                    modifier = Modifier.size(16.dp)
                )
            }

            Box(
                modifier = Modifier
                    .padding(horizontal = 2.dp)
                    .width(1.dp)
                    .height(20.dp)
                    .background(GodotHudColors.BorderSubtle)
            )

            // Grid Snap Toggle
            HudGizmoButton(
                icon = Icons.Default.GridOn,
                label = "Snap",
                active = visualSettings.gridSnap,
                onClick = onToggleGridSnap
            )

            // Collision Slope Heatmap Toggle
            HudGizmoButton(
                icon = Icons.Default.Gradient,
                label = "Slope",
                active = visualSettings.collisionHeatmap,
                accentColor = GodotHudColors.SuccessGreen,
                onClick = onToggleCollisionHeatmap
            )

            // Ruler / Measure Toggle
            HudGizmoButton(
                icon = Icons.Default.Straighten,
                label = "Ruler",
                active = toolMode == MapToolMode.RULER,
                accentColor = GodotHudColors.WarningAmber,
                onClick = onToggleRuler
            )

            // Wireframe Toggle
            HudGizmoButton(
                icon = Icons.Default.Grid4x4,
                label = "Wire",
                active = visualSettings.wireframe,
                accentColor = GodotHudColors.BlueAccent,
                onClick = onToggleWireframe
            )
        }
    }
}

@Composable
private fun HudIconToggle(
    icon: ImageVector,
    label: String,
    active: Boolean,
    onClick: () -> Unit
) {
    Row(
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(4.dp),
        modifier = Modifier
            .height(28.dp)
            .clip(RoundedCornerShape(6.dp))
            .background(if (active) GodotHudColors.CyanGlow.copy(alpha = 0.18f) else GodotHudColors.CharcoalSurface)
            .border(
                1.dp,
                if (active) GodotHudColors.CyanGlow else GodotHudColors.BorderSubtle,
                RoundedCornerShape(6.dp)
            )
            .clickable(onClick = onClick)
            .padding(horizontal = 7.dp)
    ) {
        Icon(
            imageVector = icon,
            contentDescription = label,
            tint = if (active) GodotHudColors.CyanGlow else GodotHudColors.TextPrimary,
            modifier = Modifier.size(14.dp)
        )
        Text(
            text = label,
            color = if (active) GodotHudColors.CyanGlow else GodotHudColors.TextPrimary,
            fontSize = 11.sp,
            fontWeight = if (active) FontWeight.SemiBold else FontWeight.Normal
        )
    }
}

@Composable
private fun HudGizmoButton(
    icon: ImageVector,
    label: String,
    active: Boolean,
    accentColor: Color = GodotHudColors.CyanGlow,
    onClick: () -> Unit
) {
    Row(
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(3.dp),
        modifier = Modifier
            .height(26.dp)
            .clip(RoundedCornerShape(5.dp))
            .background(if (active) accentColor.copy(alpha = 0.2f) else Color.Transparent)
            .border(
                1.dp,
                if (active) accentColor else GodotHudColors.BorderSubtle,
                RoundedCornerShape(5.dp)
            )
            .clickable(onClick = onClick)
            .padding(horizontal = 7.dp)
    ) {
        Icon(
            imageVector = icon,
            contentDescription = label,
            tint = if (active) accentColor else GodotHudColors.TextMuted,
            modifier = Modifier.size(13.dp)
        )
        Text(
            text = label,
            color = if (active) accentColor else GodotHudColors.TextMuted,
            fontSize = 10.sp,
            fontWeight = if (active) FontWeight.Bold else FontWeight.Medium
        )
    }
}
