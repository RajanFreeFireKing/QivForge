package io.qivora.qivforge.mapeditor

import androidx.compose.foundation.layout.*
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.filled.*
import androidx.compose.material3.*
import androidx.compose.runtime.*
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import io.qivora.qivforge.theme.ThemeTokens

@Composable
fun HeightmapImportDialog(
    theme: ThemeTokens,
    currentWorldSize: Float,
    currentMinHeight: Float,
    currentMaxHeight: Float,
    onPickPng: (worldSize: Float, minH: Float, maxH: Float, applyGaussianSmooth: Boolean) -> Unit,
    onLoadSample: (worldSize: Float) -> Unit,
    onSmoothCurrent: () -> Unit = {},
    onDismiss: () -> Unit
) {
    var worldSizeStr by remember { mutableStateOf(currentWorldSize.toInt().toString()) }
    var minHStr by remember { mutableStateOf(currentMinHeight.toInt().toString()) }
    var maxHStr by remember { mutableStateOf(currentMaxHeight.toInt().toString()) }
    var applyGaussianSmooth by remember { mutableStateOf(true) }

    val parsedSize = worldSizeStr.toFloatOrNull()?.coerceIn(64f, 8000f) ?: 2450f
    val parsedMin = minHStr.toFloatOrNull()?.coerceIn(-500f, 500f) ?: -20f
    val parsedMax = maxHStr.toFloatOrNull()?.coerceIn(parsedMin + 5f, 2000f) ?: 220f

    AlertDialog(
        onDismissRequest = onDismiss,
        containerColor = theme.panel,
        title = {
            Text("Heightmap Import (23399.png / PNG)", color = theme.onSurface, fontWeight = FontWeight.Bold, fontSize = 16.sp)
        },
        text = {
            Column(
                modifier = Modifier.verticalScroll(rememberScrollState()),
                verticalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                Text(
                    "Supports 8-bit & 16-bit PNG heightmaps (like 23399.png). Automatically downsamples on low-RAM devices to prevent crashes.",
                    color = theme.onSurfaceMuted,
                    fontSize = 12.sp
                )

                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    FilterChip(
                        selected = parsedSize.toInt() == 2450,
                        onClick = { worldSizeStr = "2450"; minHStr = "-20"; maxHStr = "220" },
                        label = { Text("2450m × 2450m Preset", fontSize = 11.sp) }
                    )
                    FilterChip(
                        selected = parsedSize.toInt() == 1024,
                        onClick = { worldSizeStr = "1024"; minHStr = "-10"; maxHStr = "150" },
                        label = { Text("1024m", fontSize = 11.sp) }
                    )
                }

                OutlinedTextField(
                    value = worldSizeStr,
                    onValueChange = { worldSizeStr = it.filter { ch -> ch.isDigit() || ch == '.' } },
                    label = { Text("Map Size (Meters)", color = theme.onSurfaceMuted) },
                    singleLine = true,
                    colors = OutlinedTextFieldDefaults.colors(
                        focusedTextColor = theme.onSurface,
                        unfocusedTextColor = theme.onSurface,
                        focusedBorderColor = theme.primary,
                        unfocusedBorderColor = theme.outline
                    ),
                    modifier = Modifier.fillMaxWidth()
                )

                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    OutlinedTextField(
                        value = minHStr,
                        onValueChange = { minHStr = it },
                        label = { Text("Min Y (m)", color = theme.onSurfaceMuted) },
                        singleLine = true,
                        colors = OutlinedTextFieldDefaults.colors(
                            focusedTextColor = theme.onSurface,
                            unfocusedTextColor = theme.onSurface,
                            focusedBorderColor = theme.primary,
                            unfocusedBorderColor = theme.outline
                        ),
                        modifier = Modifier.weight(1f)
                    )
                    OutlinedTextField(
                        value = maxHStr,
                        onValueChange = { maxHStr = it },
                        label = { Text("Max Y (m)", color = theme.onSurfaceMuted) },
                        singleLine = true,
                        colors = OutlinedTextFieldDefaults.colors(
                            focusedTextColor = theme.onSurface,
                            unfocusedTextColor = theme.onSurface,
                            focusedBorderColor = theme.primary,
                            unfocusedBorderColor = theme.outline
                        ),
                        modifier = Modifier.weight(1f)
                    )
                }

                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Checkbox(
                        checked = applyGaussianSmooth,
                        onCheckedChange = { applyGaussianSmooth = it }
                    )
                    Text(
                        text = "Instant Gaussian Smooth (Removes spikes)",
                        color = theme.onSurface,
                        fontSize = 12.sp
                    )
                }

                Button(
                    onClick = { onPickPng(parsedSize, parsedMin, parsedMax, applyGaussianSmooth) },
                    colors = ButtonDefaults.buttonColors(containerColor = theme.primary),
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Icon(Icons.Default.Image, contentDescription = null, modifier = Modifier.size(18.dp))
                    Spacer(Modifier.width(8.dp))
                    Text("Pick PNG File (23399.png)", color = theme.onPrimary)
                }

                OutlinedButton(
                    onClick = { onLoadSample(parsedSize) },
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Icon(Icons.Default.Terrain, contentDescription = null, modifier = Modifier.size(18.dp))
                    Spacer(Modifier.width(8.dp))
                    Text("Generate Sample ${parsedSize.toInt()}m Map", color = theme.onSurface)
                }

                OutlinedButton(
                    onClick = onSmoothCurrent,
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Text("Gaussian Smooth Current Terrain", color = theme.primary, fontSize = 12.sp)
                }
            }
        },
        confirmButton = {
            TextButton(onClick = onDismiss) {
                Text("Close", color = theme.onSurfaceMuted)
            }
        }
    )
}

@Composable
fun SceneJsonDialog(
    theme: ThemeTokens,
    hasAutoSave: Boolean,
    onExportJson: () -> Unit,
    onImportJson: () -> Unit,
    onSaveAutoSaveNow: () -> Unit,
    onRestoreAutoSave: () -> Unit,
    onDismiss: () -> Unit
) {
    AlertDialog(
        onDismissRequest = onDismiss,
        containerColor = theme.panel,
        title = {
            Text("Map Layout Save / Load (JSON)", color = theme.onSurface, fontWeight = FontWeight.Bold, fontSize = 16.sp)
        },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                Text(
                    "Saves terrain heightmap, Grass/Sand/Rock/Road splats, placed .glb props, animation states, and camera pose in a portable JSON layout.",
                    color = theme.onSurfaceMuted,
                    fontSize = 12.sp
                )

                Button(
                    onClick = onExportJson,
                    colors = ButtonDefaults.buttonColors(containerColor = theme.primary),
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Icon(Icons.Default.SaveAs, contentDescription = null, modifier = Modifier.size(18.dp))
                    Spacer(Modifier.width(8.dp))
                    Text("Save Layout JSON to Storage", color = theme.onPrimary)
                }

                OutlinedButton(
                    onClick = onImportJson,
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Icon(Icons.Default.FolderOpen, contentDescription = null, modifier = Modifier.size(18.dp))
                    Spacer(Modifier.width(8.dp))
                    Text("Load Layout JSON File", color = theme.onSurface)
                }

                HorizontalDivider(color = theme.outline)

                OutlinedButton(
                    onClick = onSaveAutoSaveNow,
                    modifier = Modifier.fillMaxWidth()
                ) {
                    Icon(Icons.Default.Save, contentDescription = null, modifier = Modifier.size(18.dp))
                    Spacer(Modifier.width(8.dp))
                    Text("Checkpoint Auto-Save Now", color = theme.accent)
                }

                if (hasAutoSave) {
                    OutlinedButton(
                        onClick = onRestoreAutoSave,
                        modifier = Modifier.fillMaxWidth()
                    ) {
                        Icon(Icons.Default.Restore, contentDescription = null, modifier = Modifier.size(18.dp))
                        Spacer(Modifier.width(8.dp))
                        Text("Restore Last Auto-Save", color = theme.warning)
                    }
                }
            }
        },
        confirmButton = {
            TextButton(onClick = onDismiss) {
                Text("Close", color = theme.onSurfaceMuted)
            }
        }
    )
}

@Composable
fun MeshExportDialog(
    theme: ThemeTokens,
    onExportMesh: (format: String, lodStep: Int, includeColors: Boolean) -> Unit,
    onDismiss: () -> Unit
) {
    var selectedFormat by remember { mutableStateOf("glb") }
    var selectedLodStep by remember { mutableIntStateOf(8) } // 8 = Low-Poly (~32k tris), 4 = Med (~131k), 2 = High (~524k)
    var includeColors by remember { mutableStateOf(true) }

    val estInfo = when (selectedLodStep) {
        8 -> "129×129 grid · 32,768 tris · ~1.5 MB (Fast)"
        4 -> "257×257 grid · 131,072 tris · ~5.5 MB (Balanced)"
        else -> "513×513 grid · 524,288 tris · ~22 MB (Heavy)"
    }

    AlertDialog(
        onDismissRequest = onDismiss,
        containerColor = theme.panel,
        title = {
            Text("Export Complete Scene (.GLB / .OBJ)", color = theme.onSurface, fontWeight = FontWeight.Bold, fontSize = 16.sp)
        },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
                Text(
                    "Includes sculpted terrain, splat vertex colors, road ribbons & placed 3D objects.",
                    color = theme.onSurfaceMuted,
                    fontSize = 11.sp
                )
                Text("Format", color = theme.onSurface, fontSize = 13.sp, fontWeight = FontWeight.SemiBold)
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    FilterChip(
                        selected = selectedFormat == "glb",
                        onClick = { selectedFormat = "glb" },
                        label = { Text(".GLB (glTF 2.0 Binary)", fontSize = 12.sp) }
                    )
                    FilterChip(
                        selected = selectedFormat == "obj",
                        onClick = { selectedFormat = "obj" },
                        label = { Text(".OBJ (Wavefront)", fontSize = 12.sp) }
                    )
                }

                Text("Export Detail (Streaming Low-RAM)", color = theme.onSurface, fontSize = 13.sp, fontWeight = FontWeight.SemiBold)
                Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                    FilterChip(
                        selected = selectedLodStep == 8,
                        onClick = { selectedLodStep = 8 },
                        label = { Text("Low-Poly", fontSize = 11.sp) }
                    )
                    FilterChip(
                        selected = selectedLodStep == 4,
                        onClick = { selectedLodStep = 4 },
                        label = { Text("Medium", fontSize = 11.sp) }
                    )
                    FilterChip(
                        selected = selectedLodStep == 2,
                        onClick = { selectedLodStep = 2 },
                        label = { Text("High", fontSize = 11.sp) }
                    )
                }
                Text(estInfo, color = theme.accent, fontSize = 11.sp)

                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween
                ) {
                    Text("Bake Splat Colors (Grass/Sand/Rock/Road)", color = theme.onSurface, fontSize = 12.sp, modifier = Modifier.weight(1f))
                    Switch(checked = includeColors, onCheckedChange = { includeColors = it })
                }
            }
        },
        confirmButton = {
            Button(
                onClick = { onExportMesh(selectedFormat, selectedLodStep, includeColors) },
                colors = ButtonDefaults.buttonColors(containerColor = theme.primary)
            ) {
                Icon(Icons.Default.Download, contentDescription = null, modifier = Modifier.size(16.dp))
                Spacer(Modifier.width(6.dp))
                Text("Export .${selectedFormat.uppercase()}", color = theme.onPrimary)
            }
        },
        dismissButton = {
            TextButton(onClick = onDismiss) {
                Text("Cancel", color = theme.onSurfaceMuted)
            }
        }
    )
}
