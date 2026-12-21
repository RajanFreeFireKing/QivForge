package io.qivora.qivforge.mapeditor

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.*
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import io.qivora.qivforge.engine.NativeBridge

// =============================================================================
// LEFT DOCK: Godot Hierarchical Scene Tree + Glass Opacity + Mini-Mode
// =============================================================================
@Composable
fun SceneTreeGlassDock(
    propsList: List<MapPropUiItem>,
    selectedPropId: Int,
    selectedPropIds: Set<Int> = emptySet(),
    multiSelectMode: Boolean = false,
    worldSizeMeters: Float,
    opacity: Float,
    miniMode: Boolean,
    onOpacityChange: (Float) -> Unit,
    onToggleMiniMode: () -> Unit,
    onToggleMultiSelectMode: () -> Unit = {},
    onCollapse: () -> Unit,
    onFocusIslandOverview: () -> Unit,
    onSelectProp: (Int) -> Unit,
    onFocusProp: (Int) -> Unit,
    onToggleVisible: (Int, Boolean) -> Unit,
    onToggleLocked: (Int, Boolean) -> Unit,
    onDuplicateProp: (Int) -> Unit,
    onRenameProp: (Int, String) -> Unit,
    onDeleteProp: (Int) -> Unit,
    modifier: Modifier = Modifier
) {
    var expandedFolders by remember {
        mutableStateOf(SceneHierarchyCategories.toSet())
    }
    var renameTarget by remember { mutableStateOf<MapPropUiItem?>(null) }

    val glassBg = GodotHudColors.CharcoalBg.copy(alpha = opacity.coerceIn(0.25f, 0.98f))
    val glowBorder = GodotHudColors.CyanGlow.copy(alpha = 0.42f)

    if (miniMode) {
        Column(
            modifier = modifier
                .width(48.dp)
                .fillMaxHeight()
                .clip(RoundedCornerShape(12.dp))
                .background(glassBg)
                .border(1.dp, glowBorder, RoundedCornerShape(12.dp))
                .padding(vertical = 6.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(6.dp)
        ) {
            MiniDockIconButton(
                icon = Icons.Default.UnfoldMore,
                tooltip = "Expand Tree",
                tint = GodotHudColors.CyanGlow,
                onClick = onToggleMiniMode
            )
            MiniDockIconButton(
                icon = Icons.Default.Terrain,
                tooltip = "Terrain",
                tint = GodotHudColors.SuccessGreen,
                onClick = onFocusIslandOverview
            )
            HorizontalDivider(color = GodotHudColors.BorderSubtle, modifier = Modifier.padding(horizontal = 8.dp))

            LazyColumn(
                modifier = Modifier.weight(1f),
                horizontalAlignment = Alignment.CenterHorizontally,
                verticalArrangement = Arrangement.spacedBy(5.dp)
            ) {
                items(propsList, key = { it.id }) { prop ->
                    val isSel = prop.id == selectedPropId || prop.id in selectedPropIds
                    Box(
                        contentAlignment = Alignment.Center,
                        modifier = Modifier
                            .size(34.dp)
                            .clip(RoundedCornerShape(8.dp))
                            .background(
                                if (isSel) GodotHudColors.CyanGlow.copy(alpha = 0.28f)
                                else GodotHudColors.CharcoalSurface.copy(alpha = 0.6f)
                            )
                            .border(
                                1.dp,
                                when {
                                    isSel -> GodotHudColors.CyanGlow
                                    prop.locked -> GodotHudColors.WarningAmber.copy(alpha = 0.65f)
                                    else -> GodotHudColors.BorderSubtle
                                },
                                RoundedCornerShape(8.dp)
                            )
                            .clickable { onSelectProp(prop.id) }
                    ) {
                        Icon(
                            imageVector = categoryIconFor(prop.category),
                            contentDescription = prop.name,
                            tint = when {
                                !prop.visible -> GodotHudColors.TextMuted.copy(alpha = 0.35f)
                                isSel -> GodotHudColors.CyanGlow
                                prop.locked -> GodotHudColors.WarningAmber
                                else -> GodotHudColors.TextPrimary
                            },
                            modifier = Modifier.size(16.dp)
                        )
                    }
                }
            }

            MiniDockIconButton(
                icon = Icons.Default.KeyboardArrowLeft,
                tooltip = "Hide Dock",
                tint = GodotHudColors.TextMuted,
                onClick = onCollapse
            )
        }
    } else {
        Column(
            modifier = modifier
                .width(226.dp)
                .fillMaxHeight()
                .clip(RoundedCornerShape(12.dp))
                .background(glassBg)
                .border(1.dp, glowBorder, RoundedCornerShape(12.dp))
                .padding(8.dp),
            verticalArrangement = Arrangement.spacedBy(6.dp)
        ) {
            // Dock Header
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(5.dp)
                ) {
                    Icon(Icons.Default.AccountTree, null, tint = GodotHudColors.CyanGlow, modifier = Modifier.size(15.dp))
                    Text("Scene Tree", color = GodotHudColors.TextPrimary, fontWeight = FontWeight.Bold, fontSize = 12.sp)
                    Text("(${propsList.size})", color = GodotHudColors.TextMuted, fontSize = 10.sp)
                }
                Row(horizontalArrangement = Arrangement.spacedBy(4.dp), verticalAlignment = Alignment.CenterVertically) {
                    Box(
                        modifier = Modifier
                            .clip(RoundedCornerShape(4.dp))
                            .background(if (multiSelectMode) GodotHudColors.CyanGlow.copy(alpha = 0.24f) else GodotHudColors.CharcoalSurface)
                            .border(
                                1.dp,
                                if (multiSelectMode) GodotHudColors.CyanGlow else GodotHudColors.BorderSubtle,
                                RoundedCornerShape(4.dp)
                            )
                            .clickable(onClick = onToggleMultiSelectMode)
                            .padding(horizontal = 5.dp, vertical = 2.dp)
                    ) {
                        Text(
                            text = if (selectedPropIds.size > 1) "Multi(${selectedPropIds.size})" else "Multi",
                            color = if (multiSelectMode) GodotHudColors.CyanGlow else GodotHudColors.TextMuted,
                            fontSize = 9.sp,
                            fontWeight = FontWeight.SemiBold
                        )
                    }
                    IconButton(onClick = onToggleMiniMode, modifier = Modifier.size(24.dp)) {
                        Icon(Icons.Default.UnfoldLess, "Mini Mode", tint = GodotHudColors.CyanGlow, modifier = Modifier.size(15.dp))
                    }
                    IconButton(onClick = onCollapse, modifier = Modifier.size(24.dp)) {
                        Icon(Icons.Default.KeyboardArrowLeft, "Collapse", tint = GodotHudColors.TextMuted, modifier = Modifier.size(16.dp))
                    }
                }
            }

            // Glass Opacity Slider
            DockOpacityRow(opacity = opacity, onOpacityChange = onOpacityChange)

            HorizontalDivider(color = GodotHudColors.BorderSubtle)

            // Terrain Root Row
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(6.dp),
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(7.dp))
                    .background(GodotHudColors.CharcoalSurface.copy(alpha = 0.72f))
                    .border(1.dp, GodotHudColors.BorderSubtle, RoundedCornerShape(7.dp))
                    .clickable { onFocusIslandOverview() }
                    .padding(horizontal = 8.dp, vertical = 6.dp)
            ) {
                Icon(Icons.Default.Terrain, null, tint = GodotHudColors.SuccessGreen, modifier = Modifier.size(15.dp))
                Column(modifier = Modifier.weight(1f)) {
                    Text("IslandTerrain", color = GodotHudColors.TextPrimary, fontSize = 11.sp, fontWeight = FontWeight.SemiBold)
                    Text("${worldSizeMeters.toInt()}m × ${worldSizeMeters.toInt()}m", color = GodotHudColors.TextMuted, fontSize = 9.sp)
                }
                Icon(Icons.Default.CenterFocusStrong, "Overview", tint = GodotHudColors.CyanGlow, modifier = Modifier.size(14.dp))
            }

            // Hierarchical Folders + Child Objects
            val childrenByParent = remember(propsList) { propsList.groupBy { it.parentId } }
            val topLevelByCategory = remember(propsList) {
                val validIds = propsList.map { it.id }.toSet()
                propsList.filter { it.parentId == 0 || it.parentId !in validIds }.groupBy { it.category }
            }

            LazyColumn(
                modifier = Modifier.weight(1f),
                verticalArrangement = Arrangement.spacedBy(3.dp)
            ) {
                val orderedCats = (SceneHierarchyCategories + topLevelByCategory.keys).distinct()
                orderedCats.forEach { cat ->
                    val folderItems = topLevelByCategory[cat].orEmpty()
                    val isExpanded = cat in expandedFolders
                    item(key = "folder_$cat") {
                        Row(
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(4.dp),
                            modifier = Modifier
                                .fillMaxWidth()
                                .clip(RoundedCornerShape(6.dp))
                                .clickable {
                                    expandedFolders = if (isExpanded) expandedFolders - cat else expandedFolders + cat
                                }
                                .padding(horizontal = 4.dp, vertical = 4.dp)
                        ) {
                            Icon(
                                if (isExpanded) Icons.Default.ExpandMore else Icons.Default.ChevronRight,
                                contentDescription = null,
                                tint = GodotHudColors.TextMuted,
                                modifier = Modifier.size(14.dp)
                            )
                            Icon(categoryIconFor(cat), null, tint = GodotHudColors.BlueAccent, modifier = Modifier.size(13.dp))
                            Text(
                                text = "$cat (${folderItems.size})",
                                color = GodotHudColors.TextPrimary,
                                fontSize = 11.sp,
                                fontWeight = FontWeight.Medium
                            )
                        }
                    }

                    if (isExpanded) {
                        items(folderItems, key = { it.id }) { prop ->
                            SceneTreePropRow(
                                prop = prop,
                                indentDp = 12,
                                selected = prop.id == selectedPropId || prop.id in selectedPropIds,
                                onSelect = { onSelectProp(prop.id) },
                                onFocus = { onFocusProp(prop.id) },
                                onToggleVisible = { onToggleVisible(prop.id, !prop.visible) },
                                onToggleLocked = { onToggleLocked(prop.id, !prop.locked) },
                                onDuplicate = { onDuplicateProp(prop.id) },
                                onRequestRename = { renameTarget = prop },
                                onDelete = { onDeleteProp(prop.id) }
                            )
                            // Immediate nested children if any
                            val nested = childrenByParent[prop.id].orEmpty()
                            nested.forEach { child ->
                                SceneTreePropRow(
                                    prop = child,
                                    indentDp = 24,
                                    selected = child.id == selectedPropId || child.id in selectedPropIds,
                                    onSelect = { onSelectProp(child.id) },
                                    onFocus = { onFocusProp(child.id) },
                                    onToggleVisible = { onToggleVisible(child.id, !child.visible) },
                                    onToggleLocked = { onToggleLocked(child.id, !child.locked) },
                                    onDuplicate = { onDuplicateProp(child.id) },
                                    onRequestRename = { renameTarget = child },
                                    onDelete = { onDeleteProp(child.id) }
                                )
                            }
                        }
                    }
                }
            }
        }
    }

    renameTarget?.let { target ->
        var textValue by remember(target.id) { mutableStateOf(target.name) }
        AlertDialog(
            onDismissRequest = { renameTarget = null },
            containerColor = GodotHudColors.CharcoalSurface,
            title = { Text("Rename Object", color = GodotHudColors.TextPrimary, fontSize = 15.sp, fontWeight = FontWeight.Bold) },
            text = {
                OutlinedTextField(
                    value = textValue,
                    onValueChange = { textValue = it },
                    singleLine = true,
                    label = { Text("Name") }
                )
            },
            confirmButton = {
                Button(
                    onClick = {
                        val trimmed = textValue.trim()
                        if (trimmed.isNotEmpty()) {
                            onRenameProp(target.id, trimmed)
                        }
                        renameTarget = null
                    },
                    colors = ButtonDefaults.buttonColors(containerColor = GodotHudColors.CyanGlow)
                ) {
                    Text("Rename", color = Color.Black, fontWeight = FontWeight.Bold)
                }
            },
            dismissButton = {
                TextButton(onClick = { renameTarget = null }) {
                    Text("Cancel", color = GodotHudColors.TextMuted)
                }
            }
        )
    }
}

@Composable
private fun SceneTreePropRow(
    prop: MapPropUiItem,
    indentDp: Int,
    selected: Boolean,
    onSelect: () -> Unit,
    onFocus: () -> Unit,
    onToggleVisible: () -> Unit,
    onToggleLocked: () -> Unit,
    onDuplicate: () -> Unit,
    onRequestRename: () -> Unit,
    onDelete: () -> Unit
) {
    var rowMenuOpen by remember { mutableStateOf(false) }

    Row(
        verticalAlignment = Alignment.CenterVertically,
        modifier = Modifier
            .fillMaxWidth()
            .padding(start = indentDp.dp)
            .clip(RoundedCornerShape(6.dp))
            .background(
                if (selected) GodotHudColors.CyanGlow.copy(alpha = 0.2f)
                else GodotHudColors.CharcoalSurface.copy(alpha = 0.48f)
            )
            .border(
                width = 1.dp,
                color = if (selected) GodotHudColors.CyanGlow.copy(alpha = 0.85f) else Color.Transparent,
                shape = RoundedCornerShape(6.dp)
            )
            .clickable(onClick = onSelect)
            .padding(start = 6.dp, end = 2.dp, top = 3.dp, bottom = 3.dp)
    ) {
        Icon(
            imageVector = categoryIconFor(prop.category),
            contentDescription = null,
            tint = when {
                !prop.visible -> GodotHudColors.TextMuted.copy(alpha = 0.35f)
                prop.locked -> GodotHudColors.WarningAmber
                selected -> GodotHudColors.CyanGlow
                else -> GodotHudColors.TextMuted
            },
            modifier = Modifier.size(13.dp)
        )
        Spacer(Modifier.width(5.dp))
        Text(
            text = prop.name,
            color = if (prop.visible) GodotHudColors.TextPrimary else GodotHudColors.TextMuted.copy(alpha = 0.45f),
            fontSize = 11.sp,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
            modifier = Modifier.weight(1f)
        )
        // Eye (Hide/Show) Toggle
        IconButton(onClick = onToggleVisible, modifier = Modifier.size(22.dp)) {
            Icon(
                if (prop.visible) Icons.Default.Visibility else Icons.Default.VisibilityOff,
                contentDescription = "Hide/Show",
                tint = if (prop.visible) GodotHudColors.BlueAccent else GodotHudColors.TextMuted.copy(alpha = 0.4f),
                modifier = Modifier.size(13.dp)
            )
        }
        // Lock (Freeze) Toggle
        IconButton(onClick = onToggleLocked, modifier = Modifier.size(22.dp)) {
            Icon(
                if (prop.locked) Icons.Default.Lock else Icons.Default.LockOpen,
                contentDescription = "Lock/Unlock",
                tint = if (prop.locked) GodotHudColors.WarningAmber else GodotHudColors.TextMuted.copy(alpha = 0.55f),
                modifier = Modifier.size(13.dp)
            )
        }
        // Overflow: Focus / Duplicate / Rename / Delete
        Box {
            IconButton(onClick = { rowMenuOpen = true }, modifier = Modifier.size(22.dp)) {
                Icon(Icons.Default.MoreVert, "Actions", tint = GodotHudColors.TextMuted, modifier = Modifier.size(13.dp))
            }
            DropdownMenu(
                expanded = rowMenuOpen,
                onDismissRequest = { rowMenuOpen = false },
                modifier = Modifier.background(GodotHudColors.CharcoalSurface)
            ) {
                DropdownMenuItem(
                    text = { Text("Focus Camera", color = GodotHudColors.TextPrimary, fontSize = 12.sp) },
                    leadingIcon = { Icon(Icons.Default.CenterFocusStrong, null, tint = GodotHudColors.CyanGlow, modifier = Modifier.size(16.dp)) },
                    onClick = { rowMenuOpen = false; onFocus() }
                )
                DropdownMenuItem(
                    text = { Text("Duplicate", color = GodotHudColors.TextPrimary, fontSize = 12.sp) },
                    leadingIcon = { Icon(Icons.Default.ContentCopy, null, tint = GodotHudColors.BlueAccent, modifier = Modifier.size(16.dp)) },
                    onClick = { rowMenuOpen = false; onDuplicate() }
                )
                DropdownMenuItem(
                    text = { Text("Rename", color = GodotHudColors.TextPrimary, fontSize = 12.sp) },
                    leadingIcon = { Icon(Icons.Default.Edit, null, tint = GodotHudColors.TextPrimary, modifier = Modifier.size(16.dp)) },
                    onClick = { rowMenuOpen = false; onRequestRename() }
                )
                DropdownMenuItem(
                    text = { Text("Delete", color = GodotHudColors.DangerRed, fontSize = 12.sp) },
                    leadingIcon = { Icon(Icons.Default.Delete, null, tint = GodotHudColors.DangerRed, modifier = Modifier.size(16.dp)) },
                    onClick = { rowMenuOpen = false; onDelete() }
                )
            }
        }
    }
}

// =============================================================================
// RIGHT DOCK: Real-Time Inspector (X/Y/Z Numeric + Materials + Brush Sliders)
// =============================================================================
@Composable
fun InspectorGlassDock(
    selectedProp: MapPropUiItem?,
    selectedPropIds: Set<Int> = emptySet(),
    brushSizeMeters: Float,
    brushStrength: Float,
    brushFalloff: Int,
    selectedSplatLayer: Int,
    visualSettings: MapVisualSettingsUi,
    drawDistanceMeters: Float = 2600f,
    opacity: Float,
    miniMode: Boolean,
    onOpacityChange: (Float) -> Unit,
    onToggleMiniMode: () -> Unit,
    onCollapse: () -> Unit,
    onBrushSizeChange: (Float) -> Unit,
    onBrushStrengthChange: (Float) -> Unit,
    onBrushFalloffChange: (Int) -> Unit,
    onSelectSplatLayer: (Int) -> Unit,
    onGridSnapStepChange: (Float) -> Unit,
    onDrawDistanceChange: (Float) -> Unit = {},
    onVisualSettingsChange: (MapVisualSettingsUi) -> Unit = {},
    onFocusSelected: () -> Unit,
    onSnapToGround: () -> Unit,
    onSnapAndAlignSelected: () -> Unit = {},
    onToggleLocked: (Int, Boolean) -> Unit,
    onDuplicateProp: (Int) -> Unit,
    onDuplicateGroup: () -> Unit = {},
    onSaveSelectionAsPrefab: () -> Unit = {},
    onRotateGroupY: (Float) -> Unit = {},
    onScaleGroup: (Float) -> Unit = {},
    onDeleteGroup: () -> Unit = {},
    onClearSelection: () -> Unit = {},
    onTransformUpdate: (Float, Float, Float, Float, Float, Float, Float, Float, Float) -> Unit,
    onAnimChange: (animIdx: Int, playing: Boolean, loop: Boolean, timeSec: Float) -> Unit,
    onDeleteProp: (Int) -> Unit,
    modifier: Modifier = Modifier
) {
    val glassBg = GodotHudColors.CharcoalBg.copy(alpha = opacity.coerceIn(0.25f, 0.98f))
    val glowBorder = GodotHudColors.BlueAccent.copy(alpha = 0.42f)

    if (miniMode) {
        Column(
            modifier = modifier
                .width(48.dp)
                .fillMaxHeight()
                .clip(RoundedCornerShape(12.dp))
                .background(glassBg)
                .border(1.dp, glowBorder, RoundedCornerShape(12.dp))
                .padding(vertical = 6.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(6.dp)
        ) {
            MiniDockIconButton(
                icon = Icons.Default.UnfoldMore,
                tooltip = "Expand Inspector",
                tint = GodotHudColors.BlueAccent,
                onClick = onToggleMiniMode
            )
            if (selectedProp != null) {
                MiniDockIconButton(
                    icon = Icons.Default.CenterFocusStrong,
                    tooltip = "Focus",
                    tint = GodotHudColors.CyanGlow,
                    onClick = onFocusSelected
                )
                MiniDockIconButton(
                    icon = Icons.Default.VerticalAlignBottom,
                    tooltip = "Snap Ground",
                    tint = GodotHudColors.SuccessGreen,
                    onClick = { if (!selectedProp.locked) onSnapToGround() }
                )
                MiniDockIconButton(
                    icon = if (selectedProp.locked) Icons.Default.Lock else Icons.Default.LockOpen,
                    tooltip = "Lock",
                    tint = if (selectedProp.locked) GodotHudColors.WarningAmber else GodotHudColors.TextMuted,
                    onClick = { onToggleLocked(selectedProp.id, !selectedProp.locked) }
                )
                MiniDockIconButton(
                    icon = Icons.Default.ContentCopy,
                    tooltip = "Duplicate",
                    tint = GodotHudColors.BlueAccent,
                    onClick = { onDuplicateProp(selectedProp.id) }
                )
                MiniDockIconButton(
                    icon = Icons.Default.Delete,
                    tooltip = "Delete",
                    tint = GodotHudColors.DangerRed,
                    onClick = { onDeleteProp(selectedProp.id) }
                )
            } else {
                MiniDockIconButton(
                    icon = Icons.Default.Brush,
                    tooltip = "Brush Settings",
                    tint = GodotHudColors.CyanGlow,
                    onClick = onToggleMiniMode
                )
                MiniDockIconButton(
                    icon = Icons.Default.Texture,
                    tooltip = "Material Slots",
                    tint = GodotHudColors.BlueAccent,
                    onClick = onToggleMiniMode
                )
            }
            Spacer(Modifier.weight(1f))
            MiniDockIconButton(
                icon = Icons.Default.KeyboardArrowRight,
                tooltip = "Hide Dock",
                tint = GodotHudColors.TextMuted,
                onClick = onCollapse
            )
        }
        return
    }

    Column(
        modifier = modifier
            .width(238.dp)
            .fillMaxHeight()
            .clip(RoundedCornerShape(12.dp))
            .background(glassBg)
            .border(1.dp, glowBorder, RoundedCornerShape(12.dp))
            .padding(8.dp),
        verticalArrangement = Arrangement.spacedBy(6.dp)
    ) {
        // Header
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween
        ) {
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(5.dp)
            ) {
                Icon(Icons.Default.Tune, null, tint = GodotHudColors.BlueAccent, modifier = Modifier.size(15.dp))
                Text("Inspector", color = GodotHudColors.TextPrimary, fontWeight = FontWeight.Bold, fontSize = 12.sp)
            }
            Row(horizontalArrangement = Arrangement.spacedBy(2.dp)) {
                IconButton(onClick = onToggleMiniMode, modifier = Modifier.size(24.dp)) {
                    Icon(Icons.Default.UnfoldLess, "Mini Mode", tint = GodotHudColors.BlueAccent, modifier = Modifier.size(15.dp))
                }
                IconButton(onClick = onCollapse, modifier = Modifier.size(24.dp)) {
                    Icon(Icons.Default.KeyboardArrowRight, "Collapse", tint = GodotHudColors.TextMuted, modifier = Modifier.size(16.dp))
                }
            }
        }

        DockOpacityRow(opacity = opacity, onOpacityChange = onOpacityChange)
        HorizontalDivider(color = GodotHudColors.BorderSubtle)

        Column(
            modifier = Modifier
                .weight(1f)
                .verticalScroll(rememberScrollState()),
            verticalArrangement = Arrangement.spacedBy(8.dp)
        ) {
            if (selectedPropIds.size > 1) {
                MultiSelectGroupInspectorCard(
                    selectedCount = selectedPropIds.size,
                    onDuplicateGroup = onDuplicateGroup,
                    onSaveAsPrefab = onSaveSelectionAsPrefab,
                    onSnapGroundAll = onSnapToGround,
                    onAlignSlopeAll = onSnapAndAlignSelected,
                    onRotateGroupY = onRotateGroupY,
                    onScaleGroup = onScaleGroup,
                    onDeleteGroup = onDeleteGroup,
                    onClearSelection = onClearSelection
                )
                HorizontalDivider(color = GodotHudColors.BorderSubtle)
            }

            if (selectedProp != null) {
                SelectedObjectInspectorSection(
                    prop = selectedProp,
                    onFocusSelected = onFocusSelected,
                    onSnapToGround = onSnapToGround,
                    onAlignSlope = onSnapAndAlignSelected,
                    onSaveAsPrefab = onSaveSelectionAsPrefab,
                    onToggleLocked = { onToggleLocked(selectedProp.id, !selectedProp.locked) },
                    onDuplicateProp = { onDuplicateProp(selectedProp.id) },
                    onTransformUpdate = onTransformUpdate,
                    onAnimChange = onAnimChange,
                    onDelete = { onDeleteProp(selectedProp.id) }
                )
                HorizontalDivider(color = GodotHudColors.BorderSubtle)
            } else {
                Text(
                    text = "Tap any 3D object or use Multi/Box Select to edit & build compounds",
                    color = GodotHudColors.TextMuted,
                    fontSize = 10.sp
                )
            }

            // Material / Terrain Texture Slots
            Text("Material & Texture Slots", color = GodotHudColors.CyanGlow, fontWeight = FontWeight.SemiBold, fontSize = 11.sp)
            val splatSlots = listOf(
                Triple(0, "Grass", Color(0xFF4CAF50)),
                Triple(1, "Sand", Color(0xFFE5C158)),
                Triple(2, "Rock", Color(0xFF787A7E)),
                Triple(3, "Road", Color(0xFF34383F))
            )
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(4.dp)
            ) {
                splatSlots.forEach { (layerIdx, name, swatch) ->
                    val active = selectedSplatLayer == layerIdx
                    Column(
                        horizontalAlignment = Alignment.CenterHorizontally,
                        modifier = Modifier
                            .weight(1f)
                            .clip(RoundedCornerShape(6.dp))
                            .background(if (active) GodotHudColors.CyanGlow.copy(alpha = 0.2f) else GodotHudColors.CharcoalSurface)
                            .border(
                                1.dp,
                                if (active) GodotHudColors.CyanGlow else GodotHudColors.BorderSubtle,
                                RoundedCornerShape(6.dp)
                            )
                            .clickable { onSelectSplatLayer(layerIdx) }
                            .padding(vertical = 5.dp)
                    ) {
                        Box(
                            modifier = Modifier
                                .size(14.dp)
                                .clip(CircleShape)
                                .background(swatch)
                                .border(1.dp, Color.White.copy(alpha = 0.3f), CircleShape)
                        )
                        Spacer(Modifier.height(2.dp))
                        Text(name, color = GodotHudColors.TextPrimary, fontSize = 9.sp)
                    }
                }
            }

            HorizontalDivider(color = GodotHudColors.BorderSubtle)

            // Real-Time Brush Size / Strength / Falloff
            Text("Brush & Snap Settings", color = GodotHudColors.CyanGlow, fontWeight = FontWeight.SemiBold, fontSize = 11.sp)

            Column {
                Text("Brush Size: ${brushSizeMeters.toInt()} m", color = GodotHudColors.TextMuted, fontSize = 10.sp)
                Slider(
                    value = brushSizeMeters,
                    onValueChange = onBrushSizeChange,
                    valueRange = 4f..160f,
                    modifier = Modifier.height(24.dp)
                )
            }
            Column {
                Text("Brush Strength: ${(brushStrength * 100).toInt()}%", color = GodotHudColors.TextMuted, fontSize = 10.sp)
                Slider(
                    value = brushStrength,
                    onValueChange = onBrushStrengthChange,
                    valueRange = 0.05f..1.0f,
                    modifier = Modifier.height(24.dp)
                )
            }
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(4.dp)
            ) {
                listOf(0 to "Smooth", 1 to "Linear", 2 to "Sharp").forEach { (id, lbl) ->
                    val sel = brushFalloff == id
                    Box(
                        contentAlignment = Alignment.Center,
                        modifier = Modifier
                            .weight(1f)
                            .height(24.dp)
                            .clip(RoundedCornerShape(5.dp))
                            .background(if (sel) GodotHudColors.BlueAccent.copy(alpha = 0.25f) else GodotHudColors.CharcoalSurface)
                            .border(
                                1.dp,
                                if (sel) GodotHudColors.BlueAccent else GodotHudColors.BorderSubtle,
                                RoundedCornerShape(5.dp)
                            )
                            .clickable { onBrushFalloffChange(id) }
                    ) {
                        Text(lbl, color = if (sel) GodotHudColors.BlueAccent else GodotHudColors.TextMuted, fontSize = 10.sp)
                    }
                }
            }

            if (visualSettings.gridSnap) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(4.dp)
                ) {
                    Text("Grid:", color = GodotHudColors.TextMuted, fontSize = 10.sp)
                    listOf(1f, 2f, 5f, 10f).forEach { step ->
                        val sel = visualSettings.gridSnapMeters == step
                        Box(
                            contentAlignment = Alignment.Center,
                            modifier = Modifier
                                .weight(1f)
                                .height(22.dp)
                                .clip(RoundedCornerShape(4.dp))
                                .background(if (sel) GodotHudColors.CyanGlow.copy(alpha = 0.22f) else GodotHudColors.CharcoalSurface)
                                .border(1.dp, if (sel) GodotHudColors.CyanGlow else GodotHudColors.BorderSubtle, RoundedCornerShape(4.dp))
                                .clickable { onGridSnapStepChange(step) }
                        ) {
                            Text("${step.toInt()}m", color = GodotHudColors.TextPrimary, fontSize = 9.sp)
                        }
                    }
                }
            }

            HorizontalDivider(color = GodotHudColors.BorderSubtle)

            // Phase 6: World Lighting, Collision Slope Limit & Draw Distance Culling
            Text("World, Sun & Culling", color = GodotHudColors.CyanGlow, fontWeight = FontWeight.SemiBold, fontSize = 11.sp)

            Column {
                val todLabel = when {
                    visualSettings.sunElevDeg < 18f -> "Dawn/Sunset"
                    visualSettings.sunElevDeg < 38f -> "Golden"
                    visualSettings.sunElevDeg < 66f -> "Midday"
                    else -> "Overhead"
                }
                Text("Sun Angle: ${visualSettings.sunElevDeg.toInt()}° ($todLabel)", color = GodotHudColors.TextMuted, fontSize = 10.sp)
                Slider(
                    value = visualSettings.sunElevDeg,
                    onValueChange = { onVisualSettingsChange(visualSettings.copy(sunElevDeg = it)) },
                    valueRange = 5f..88f,
                    modifier = Modifier.height(24.dp)
                )
            }
            Column {
                Text("Sun Azimuth: ${visualSettings.sunAzimDeg.toInt()}°", color = GodotHudColors.TextMuted, fontSize = 10.sp)
                Slider(
                    value = visualSettings.sunAzimDeg,
                    onValueChange = { onVisualSettingsChange(visualSettings.copy(sunAzimDeg = it)) },
                    valueRange = 0f..360f,
                    modifier = Modifier.height(24.dp)
                )
            }
            Column {
                Text("Distance Fog: ${(visualSettings.fogDensity * 100).toInt()}%", color = GodotHudColors.TextMuted, fontSize = 10.sp)
                Slider(
                    value = visualSettings.fogDensity,
                    onValueChange = { onVisualSettingsChange(visualSettings.copy(fogDensity = it)) },
                    valueRange = 0f..2.0f,
                    modifier = Modifier.height(24.dp)
                )
            }
            Column {
                Text("Draw Culling: ${drawDistanceMeters.toInt()} m", color = GodotHudColors.TextMuted, fontSize = 10.sp)
                Slider(
                    value = drawDistanceMeters,
                    onValueChange = onDrawDistanceChange,
                    valueRange = 250f..4800f,
                    modifier = Modifier.height(24.dp)
                )
            }
            Column {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically
                ) {
                    Text(
                        "Walk Slope: ${visualSettings.maxWalkableSlopeDeg.toInt()}°",
                        color = if (visualSettings.collisionHeatmap) GodotHudColors.SuccessGreen else GodotHudColors.TextMuted,
                        fontSize = 10.sp
                    )
                    Text(
                        text = if (visualSettings.collisionHeatmap) "Heatmap ON" else "Heatmap OFF",
                        color = if (visualSettings.collisionHeatmap) GodotHudColors.SuccessGreen else GodotHudColors.CyanGlow,
                        fontSize = 9.sp,
                        fontWeight = FontWeight.Bold,
                        modifier = Modifier.clickable {
                            onVisualSettingsChange(visualSettings.copy(collisionHeatmap = !visualSettings.collisionHeatmap))
                        }
                    )
                }
                Slider(
                    value = visualSettings.maxWalkableSlopeDeg,
                    onValueChange = { onVisualSettingsChange(visualSettings.copy(maxWalkableSlopeDeg = it)) },
                    valueRange = 18f..70f,
                    modifier = Modifier.height(24.dp)
                )
            }
        }
    }
}

@Composable
private fun MultiSelectGroupInspectorCard(
    selectedCount: Int,
    onDuplicateGroup: () -> Unit,
    onSaveAsPrefab: () -> Unit,
    onSnapGroundAll: () -> Unit,
    onAlignSlopeAll: () -> Unit,
    onRotateGroupY: (Float) -> Unit,
    onScaleGroup: (Float) -> Unit,
    onDeleteGroup: () -> Unit,
    onClearSelection: () -> Unit
) {
    Column(
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(8.dp))
            .background(GodotHudColors.CyanGlow.copy(alpha = 0.09f))
            .border(1.dp, GodotHudColors.CyanGlow.copy(alpha = 0.55f), RoundedCornerShape(8.dp))
            .padding(7.dp),
        verticalArrangement = Arrangement.spacedBy(5.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween
        ) {
            Text(
                text = "Group Builder ($selectedCount Selected)",
                color = GodotHudColors.CyanGlow,
                fontWeight = FontWeight.Bold,
                fontSize = 11.sp
            )
            Text(
                text = "Clear",
                color = GodotHudColors.TextMuted,
                fontSize = 10.sp,
                modifier = Modifier.clickable(onClick = onClearSelection)
            )
        }
        Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(4.dp)) {
            SmallActionChip(
                label = "Copy Group",
                enabled = true,
                tint = GodotHudColors.CyanGlow,
                onClick = onDuplicateGroup,
                modifier = Modifier.weight(1f)
            )
            SmallActionChip(
                label = "Save Prefab",
                enabled = true,
                tint = GodotHudColors.BlueAccent,
                onClick = onSaveAsPrefab,
                modifier = Modifier.weight(1f)
            )
        }
        Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(4.dp)) {
            SmallActionChip(
                label = "Snap All",
                enabled = true,
                tint = GodotHudColors.SuccessGreen,
                onClick = onSnapGroundAll,
                modifier = Modifier.weight(1f)
            )
            SmallActionChip(
                label = "Align Slope",
                enabled = true,
                tint = GodotHudColors.SuccessGreen,
                onClick = onAlignSlopeAll,
                modifier = Modifier.weight(1f)
            )
            SmallActionChip(
                label = "Del All",
                enabled = true,
                tint = GodotHudColors.DangerRed,
                onClick = onDeleteGroup,
                modifier = Modifier.weight(0.75f)
            )
        }
        Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(4.dp)) {
            SmallActionChip(label = "Rot -45°", enabled = true, tint = GodotHudColors.TextPrimary, onClick = { onRotateGroupY(-45f) }, modifier = Modifier.weight(1f))
            SmallActionChip(label = "Rot +45°", enabled = true, tint = GodotHudColors.TextPrimary, onClick = { onRotateGroupY(45f) }, modifier = Modifier.weight(1f))
            SmallActionChip(label = "0.9×", enabled = true, tint = GodotHudColors.WarningAmber, onClick = { onScaleGroup(0.9f) }, modifier = Modifier.weight(0.7f))
            SmallActionChip(label = "1.1×", enabled = true, tint = GodotHudColors.WarningAmber, onClick = { onScaleGroup(1.1f) }, modifier = Modifier.weight(0.7f))
        }
    }
}

@Composable
private fun SelectedObjectInspectorSection(
    prop: MapPropUiItem,
    onFocusSelected: () -> Unit,
    onSnapToGround: () -> Unit,
    onAlignSlope: () -> Unit,
    onSaveAsPrefab: () -> Unit,
    onToggleLocked: () -> Unit,
    onDuplicateProp: () -> Unit,
    onTransformUpdate: (Float, Float, Float, Float, Float, Float, Float, Float, Float) -> Unit,
    onAnimChange: (animIdx: Int, playing: Boolean, loop: Boolean, timeSec: Float) -> Unit,
    onDelete: () -> Unit
) {
    val animCount = remember(prop.assetId) { NativeBridge.mapGetModelAnimCount(prop.assetId) }
    val animNames = remember(prop.assetId, animCount) {
        (0 until animCount).map { idx ->
            NativeBridge.mapGetModelAnimName(prop.assetId, idx).ifBlank { "Clip $idx" }
        }
    }
    val animDuration = remember(prop.assetId, prop.animIndex, animCount) {
        if (animCount > 0) NativeBridge.mapGetModelAnimDuration(prop.assetId, prop.animIndex).coerceAtLeast(0.1f)
        else 1.0f
    }
    val texCount = remember(prop.assetId) { NativeBridge.mapGetModelTextureCount(prop.assetId) }

    Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
        // Object Header + Lock Badge
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween
        ) {
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = prop.name,
                    color = GodotHudColors.TextPrimary,
                    fontWeight = FontWeight.Bold,
                    fontSize = 12.sp,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis
                )
                Text(
                    text = if (prop.locked) "${prop.category} · LOCKED (Frozen)" else "${prop.category} · Textures: $texCount",
                    color = if (prop.locked) GodotHudColors.WarningAmber else GodotHudColors.CyanGlow,
                    fontSize = 9.sp
                )
            }
            IconButton(onClick = onFocusSelected, modifier = Modifier.size(24.dp)) {
                Icon(Icons.Default.CenterFocusStrong, "Focus", tint = GodotHudColors.CyanGlow, modifier = Modifier.size(15.dp))
            }
            IconButton(onClick = onToggleLocked, modifier = Modifier.size(24.dp)) {
                Icon(
                    if (prop.locked) Icons.Default.Lock else Icons.Default.LockOpen,
                    "Toggle Lock",
                    tint = if (prop.locked) GodotHudColors.WarningAmber else GodotHudColors.TextMuted,
                    modifier = Modifier.size(15.dp)
                )
            }
        }

        // Action Bar: Ground Snap, Align Slope, Copy, Prefab, Delete
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(4.dp)
        ) {
            SmallActionChip(
                label = "Snap Ground",
                enabled = !prop.locked,
                tint = GodotHudColors.SuccessGreen,
                onClick = onSnapToGround,
                modifier = Modifier.weight(1f)
            )
            SmallActionChip(
                label = "Align Slope",
                enabled = !prop.locked,
                tint = GodotHudColors.SuccessGreen,
                onClick = onAlignSlope,
                modifier = Modifier.weight(1f)
            )
        }
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(4.dp)
        ) {
            SmallActionChip(
                label = "Copy",
                enabled = true,
                tint = GodotHudColors.BlueAccent,
                onClick = onDuplicateProp,
                modifier = Modifier.weight(1f)
            )
            SmallActionChip(
                label = "Save Group",
                enabled = true,
                tint = GodotHudColors.CyanGlow,
                onClick = onSaveAsPrefab,
                modifier = Modifier.weight(1f)
            )
            SmallActionChip(
                label = "Del",
                enabled = !prop.locked,
                tint = GodotHudColors.DangerRed,
                onClick = onDelete,
                modifier = Modifier.weight(0.75f)
            )
        }

        // Transform X/Y/Z Numeric Inputs (Live 3D Engine Updates)
        Vector3NumericEditor(
            title = "Position (m)",
            propKey = prop.id,
            x = prop.posX, y = prop.posY, z = prop.posZ,
            step = 1.0f,
            locked = prop.locked,
            onCommit = { nx, ny, nz ->
                onTransformUpdate(nx, ny, nz, prop.rotX, prop.rotY, prop.rotZ, prop.scaleX, prop.scaleY, prop.scaleZ)
            }
        )
        Vector3NumericEditor(
            title = "Rotation (°)",
            propKey = prop.id,
            x = prop.rotX, y = prop.rotY, z = prop.rotZ,
            step = 15.0f,
            locked = prop.locked,
            onCommit = { rx, ry, rz ->
                onTransformUpdate(prop.posX, prop.posY, prop.posZ, rx, ry, rz, prop.scaleX, prop.scaleY, prop.scaleZ)
            }
        )
        Vector3NumericEditor(
            title = "Scale (×)",
            propKey = prop.id,
            x = prop.scaleX, y = prop.scaleY, z = prop.scaleZ,
            step = 0.25f,
            minVal = 0.05f,
            locked = prop.locked,
            onCommit = { sx, sy, sz ->
                onTransformUpdate(prop.posX, prop.posY, prop.posZ, prop.rotX, prop.rotY, prop.rotZ, sx, sy, sz)
            }
        )

        // Animation Preview Section (Play / Pause / Timeline Scrub)
        if (animCount > 0) {
            HorizontalDivider(color = GodotHudColors.BorderSubtle)
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically
            ) {
                Text("Animation ($animCount clips)", color = GodotHudColors.CyanGlow, fontWeight = FontWeight.SemiBold, fontSize = 10.sp)
                Text(
                    text = "${"%.2f".format(prop.animTime.coerceIn(0f, animDuration))}s / ${"%.2f".format(animDuration)}s",
                    color = GodotHudColors.TextMuted,
                    fontSize = 9.sp
                )
            }
            Row(
                modifier = Modifier.horizontalScroll(rememberScrollState()),
                horizontalArrangement = Arrangement.spacedBy(4.dp)
            ) {
                animNames.forEachIndexed { idx, clipName ->
                    FilterChip(
                        selected = prop.animIndex == idx,
                        onClick = { onAnimChange(idx, prop.animPlaying, prop.animLoop, 0.0f) },
                        label = { Text(clipName, fontSize = 9.sp) },
                        modifier = Modifier.height(24.dp)
                    )
                }
            }
            Slider(
                value = prop.animTime.coerceIn(0f, animDuration),
                onValueChange = { t -> onAnimChange(prop.animIndex, false, prop.animLoop, t) },
                valueRange = 0f..animDuration,
                modifier = Modifier.fillMaxWidth().height(24.dp)
            )
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(4.dp),
                verticalAlignment = Alignment.CenterVertically
            ) {
                Button(
                    onClick = { onAnimChange(prop.animIndex, !prop.animPlaying, prop.animLoop, -1.0f) },
                    colors = ButtonDefaults.buttonColors(
                        containerColor = if (prop.animPlaying) GodotHudColors.WarningAmber else GodotHudColors.SuccessGreen
                    ),
                    contentPadding = PaddingValues(horizontal = 8.dp, vertical = 0.dp),
                    modifier = Modifier.weight(1f).height(26.dp)
                ) {
                    Icon(
                        if (prop.animPlaying) Icons.Default.Pause else Icons.Default.PlayArrow,
                        contentDescription = null,
                        tint = Color.Black,
                        modifier = Modifier.size(14.dp)
                    )
                    Spacer(Modifier.width(3.dp))
                    Text(if (prop.animPlaying) "Pause" else "Play", color = Color.Black, fontSize = 10.sp, fontWeight = FontWeight.Bold)
                }
                IconButton(
                    onClick = { onAnimChange(prop.animIndex, prop.animPlaying, prop.animLoop, 0.0f) },
                    modifier = Modifier.size(26.dp)
                ) {
                    Icon(Icons.Default.Replay, "Reset Anim", tint = GodotHudColors.TextPrimary, modifier = Modifier.size(15.dp))
                }
                FilterChip(
                    selected = prop.animLoop,
                    onClick = { onAnimChange(prop.animIndex, prop.animPlaying, !prop.animLoop, -1.0f) },
                    label = { Text("Loop", fontSize = 9.sp) },
                    modifier = Modifier.height(24.dp)
                )
            }
        }
    }
}

@Composable
private fun Vector3NumericEditor(
    title: String,
    propKey: Int,
    x: Float,
    y: Float,
    z: Float,
    step: Float,
    minVal: Float = -Float.MAX_VALUE,
    locked: Boolean,
    onCommit: (Float, Float, Float) -> Unit
) {
    Column(verticalArrangement = Arrangement.spacedBy(3.dp)) {
        Text(title, color = GodotHudColors.TextMuted, fontSize = 10.sp, fontWeight = FontWeight.Medium)
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(4.dp)
        ) {
            AxisField(
                axisLabel = "X",
                axisColor = Color(0xFFEF4444),
                propKey = propKey,
                value = x,
                step = step,
                minVal = minVal,
                enabled = !locked,
                onValueChange = { onCommit(it, y, z) },
                modifier = Modifier.weight(1f)
            )
            AxisField(
                axisLabel = "Y",
                axisColor = Color(0xFF22C55E),
                propKey = propKey,
                value = y,
                step = step,
                minVal = minVal,
                enabled = !locked,
                onValueChange = { onCommit(x, it, z) },
                modifier = Modifier.weight(1f)
            )
            AxisField(
                axisLabel = "Z",
                axisColor = Color(0xFF3B82F6),
                propKey = propKey,
                value = z,
                step = step,
                minVal = minVal,
                enabled = !locked,
                onValueChange = { onCommit(x, y, it) },
                modifier = Modifier.weight(1f)
            )
        }
    }
}

@Composable
private fun AxisField(
    axisLabel: String,
    axisColor: Color,
    propKey: Int,
    value: Float,
    step: Float,
    minVal: Float,
    enabled: Boolean,
    onValueChange: (Float) -> Unit,
    modifier: Modifier = Modifier
) {
    var isFocused by remember { mutableStateOf(false) }
    var draft by remember(propKey) { mutableStateOf("%.1f".format(value)) }

    LaunchedEffect(propKey, value, isFocused) {
        if (!isFocused) {
            draft = if (step < 0.5f) "%.2f".format(value) else "%.1f".format(value)
        }
    }

    Column(
        modifier = modifier
            .clip(RoundedCornerShape(5.dp))
            .background(GodotHudColors.CharcoalSurface)
            .border(
                1.dp,
                if (isFocused) GodotHudColors.CyanGlow else GodotHudColors.BorderSubtle,
                RoundedCornerShape(5.dp)
            )
            .padding(horizontal = 3.dp, vertical = 2.dp),
        horizontalAlignment = Alignment.CenterHorizontally
    ) {
        Row(
            verticalAlignment = Alignment.CenterVertically,
            modifier = Modifier.fillMaxWidth()
        ) {
            Text(axisLabel, color = axisColor, fontSize = 9.sp, fontWeight = FontWeight.Bold)
            Spacer(Modifier.width(2.dp))
            BasicTextField(
                value = draft,
                onValueChange = { txt ->
                    draft = txt
                    val parsed = txt.toFloatOrNull()
                    if (parsed != null && parsed.isFinite()) {
                        onValueChange(parsed.coerceAtLeast(minVal))
                    }
                },
                enabled = enabled,
                singleLine = true,
                cursorBrush = SolidColor(GodotHudColors.CyanGlow),
                textStyle = TextStyle(
                    color = if (enabled) GodotHudColors.TextPrimary else GodotHudColors.TextMuted,
                    fontSize = 10.sp
                ),
                keyboardOptions = KeyboardOptions(
                    keyboardType = KeyboardType.Decimal,
                    imeAction = ImeAction.Done
                ),
                keyboardActions = KeyboardActions(
                    onDone = {
                        val parsed = draft.toFloatOrNull()
                        if (parsed != null && parsed.isFinite()) {
                            onValueChange(parsed.coerceAtLeast(minVal))
                        }
                    }
                ),
                modifier = Modifier
                    .weight(1f)
                    .onFocusChanged { isFocused = it.isFocused }
            )
        }
        if (enabled) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                Text(
                    text = "−",
                    color = GodotHudColors.TextMuted,
                    fontSize = 11.sp,
                    fontWeight = FontWeight.Bold,
                    modifier = Modifier
                        .clip(RoundedCornerShape(3.dp))
                        .clickable { onValueChange((value - step).coerceAtLeast(minVal)) }
                        .padding(horizontal = 4.dp)
                )
                Text(
                    text = "+",
                    color = GodotHudColors.CyanGlow,
                    fontSize = 11.sp,
                    fontWeight = FontWeight.Bold,
                    modifier = Modifier
                        .clip(RoundedCornerShape(3.dp))
                        .clickable { onValueChange((value + step).coerceAtLeast(minVal)) }
                        .padding(horizontal = 4.dp)
                )
            }
        }
    }
}

@Composable
private fun DockOpacityRow(
    opacity: Float,
    onOpacityChange: (Float) -> Unit
) {
    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(6.dp)
    ) {
        Icon(Icons.Default.Opacity, "Opacity", tint = GodotHudColors.CyanGlow, modifier = Modifier.size(13.dp))
        Text("${(opacity * 100).toInt()}%", color = GodotHudColors.TextMuted, fontSize = 10.sp, modifier = Modifier.width(30.dp))
        Slider(
            value = opacity,
            onValueChange = onOpacityChange,
            valueRange = 0.25f..0.98f,
            modifier = Modifier.weight(1f).height(20.dp)
        )
    }
}

@Composable
private fun SmallActionChip(
    label: String,
    enabled: Boolean,
    tint: Color,
    onClick: () -> Unit,
    modifier: Modifier = Modifier
) {
    Box(
        contentAlignment = Alignment.Center,
        modifier = modifier
            .height(24.dp)
            .clip(RoundedCornerShape(5.dp))
            .background(if (enabled) tint.copy(alpha = 0.16f) else GodotHudColors.CharcoalSurface)
            .border(
                1.dp,
                if (enabled) tint.copy(alpha = 0.65f) else GodotHudColors.BorderSubtle,
                RoundedCornerShape(5.dp)
            )
            .clickable(enabled = enabled, onClick = onClick)
    ) {
        Text(
            text = label,
            color = if (enabled) tint else GodotHudColors.TextMuted.copy(alpha = 0.4f),
            fontSize = 9.sp,
            fontWeight = FontWeight.SemiBold,
            maxLines = 1
        )
    }
}

@Composable
private fun MiniDockIconButton(
    icon: ImageVector,
    tooltip: String,
    tint: Color,
    onClick: () -> Unit
) {
    IconButton(
        onClick = onClick,
        modifier = Modifier
            .size(32.dp)
            .clip(RoundedCornerShape(8.dp))
            .background(GodotHudColors.CharcoalSurface.copy(alpha = 0.72f))
            .border(1.dp, GodotHudColors.BorderSubtle, RoundedCornerShape(8.dp))
    ) {
        Icon(icon, contentDescription = tooltip, tint = tint, modifier = Modifier.size(16.dp))
    }
}

private fun categoryIconFor(category: String): ImageVector = when (category) {
    "Houses" -> Icons.Default.Home
    "Trees" -> Icons.Default.Nature
    "Roads" -> Icons.Default.LinearScale
    "Markers" -> Icons.Default.Place
    else -> Icons.Default.Widgets
}
