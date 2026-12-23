set(SLIC3R_SHARED_FILES
        include/Slic3r/App/Plater/PlaterScenePresenter.hpp
        src/Slic3r/App/Plater/PlaterScenePresenter.cpp
        src/Slic3r/App/Plater/RibbonMeshGenerator.hpp
        src/Slic3r/App/Plater/RibbonMeshGenerator.cpp
        include/Slic3r/App/Plater/PlaterRenderModule.hpp
        src/Slic3r/App/Plater/PlaterRenderModule.cpp
        include/Slic3r/App/Plater/ToolGizmosUiInfo.hpp
        src/Slic3r/App/Plater/ToolGizmosUiInfo.cpp
        include/Slic3r/App/Plater/PlaterCameraGizmo.hpp
        src/Slic3r/App/Plater/PlaterCameraGizmo.cpp
        include/Slic3r/App/Plater/GizmoNodeTag.hpp
        include/Slic3r/App/Plater/NodePredicates.hpp
        include/Slic3r/App/Plater/QuickSelectGizmo.hpp
        src/Slic3r/App/Plater/QuickSelectGizmo.cpp
        include/Slic3r/App/Plater/QuickDragGizmo.hpp
        src/Slic3r/App/Plater/QuickDragGizmo.cpp
        include/Slic3r/App/Plater/BedSelectGizmo.hpp
        src/Slic3r/App/Plater/BedSelectGizmo.cpp
        include/Slic3r/App/Plater/ContextMenuGizmo.hpp
        src/Slic3r/App/Plater/ContextMenuGizmo.cpp
        include/Slic3r/App/Plater/SelectionHandler.hpp
        src/Slic3r/App/Plater/SelectionHandler.cpp
        include/Slic3r/App/Plater/PlaceOnBedButton.hpp
        src/Slic3r/App/Plater/PlaceOnBedButton.cpp
        include/Slic3r/App/Plater/TripleInput.hpp
        src/Slic3r/App/Plater/TripleInput.cpp
        include/Slic3r/App/Plater/TranslationGizmo.hpp
        src/Slic3r/App/Plater/TranslationGizmo.cpp
        include/Slic3r/App/Plater/ScaleGizmo.hpp
        src/Slic3r/App/Plater/ScaleGizmo.cpp
        include/Slic3r/App/Plater/ScaleDialog.hpp
        src/Slic3r/App/Plater/ScaleDialog.cpp
        include/Slic3r/App/Plater/ScaleWidget.hpp
        src/Slic3r/App/Plater/ScaleWidget.cpp
        include/Slic3r/App/Plater/TranslationDialog.hpp
        src/Slic3r/App/Plater/TranslationDialog.cpp
        include/Slic3r/App/Plater/ReferenceFramePicker.hpp
        src/Slic3r/App/Plater/ReferenceFramePicker.cpp
        include/Slic3r/App/Plater/RotationGizmo.hpp
        src/Slic3r/App/Plater/RotationGizmo.cpp
        include/Slic3r/App/Plater/RotationDialog.hpp
        src/Slic3r/App/Plater/RotationDialog.cpp
        include/Slic3r/App/Plater/PlaceOnFaceGizmo.hpp
        src/Slic3r/App/Plater/PlaceOnFaceGizmo.cpp
        src/Slic3r/App/Plater/PlaceOnFaceGizmoPlanes.hpp
        src/Slic3r/App/Plater/PlaceOnFaceGizmoPlanes.cpp
        include/Slic3r/App/Plater/SimplifyGizmo.hpp
        src/Slic3r/App/Plater/SimplifyGizmo.cpp
        include/Slic3r/App/Plater/SimplifyNotification.hpp
        src/Slic3r/App/Plater/SimplifyNotification.cpp
        include/Slic3r/App/Plater/MeshErrorsNotification.hpp
        src/Slic3r/App/Plater/MeshErrorsNotification.cpp
        include/Slic3r/App/Plater/MeshErrorsOverlay.hpp
        src/Slic3r/App/Plater/MeshErrorsOverlay.cpp
        include/Slic3r/App/Plater/SimplifyDialog.hpp
        src/Slic3r/App/Plater/SimplifyDialog.cpp
        include/Slic3r/App/Plater/ArrangeDialog.hpp
        src/Slic3r/App/Plater/ArrangeDialog.cpp
        include/Slic3r/App/Plater/ArrangeGizmo.hpp
        src/Slic3r/App/Plater/ArrangeGizmo.cpp
        include/Slic3r/App/Plater/PlaterSceneLayer.hpp
        include/Slic3r/App/Plater/PlaterRenderLayout.hpp
        src/Slic3r/App/Plater/PlaterRenderLayout.cpp
        include/Slic3r/App/Plater/History.hpp
        src/Slic3r/App/Plater/History.cpp
        include/Slic3r/App/Plater/SidebarPlaterActionButtons.hpp
        src/Slic3r/App/Plater/SidebarPlaterActionButtons.cpp
        include/Slic3r/App/Plater/PaintOnGizmoBase.hpp
        src/Slic3r/App/Plater/PaintOnGizmoBase.cpp
        include/Slic3r/App/Plater/PaintOnGizmoHelper.hpp
        src/Slic3r/App/Plater/PaintOnGizmoHelper.cpp
        include/Slic3r/App/Plater/PaintOnSupportsGizmo.hpp
        src/Slic3r/App/Plater/PaintOnSupportsGizmo.cpp
        include/Slic3r/App/Plater/PaintOnSupportsDialog.hpp
        src/Slic3r/App/Plater/PaintOnSupportsDialog.cpp
        include/Slic3r/App/Plater/SlaGizmoBase.hpp
        src/Slic3r/App/Plater/SlaGizmoBase.cpp
        include/Slic3r/App/Plater/SlaSupportPointsGizmo.hpp
        src/Slic3r/App/Plater/SlaSupportPointsGizmo.cpp
        include/Slic3r/App/Plater/SlaSupportPointsDialog.hpp
        src/Slic3r/App/Plater/SlaSupportPointsDialog.cpp
        include/Slic3r/App/Plater/SlaHollowGizmo.hpp
        src/Slic3r/App/Plater/SlaHollowGizmo.cpp
        include/Slic3r/App/Plater/SlaHollowDialog.hpp
        src/Slic3r/App/Plater/SlaHollowDialog.cpp
        include/Slic3r/App/Plater/PaintOnSeamsGizmo.hpp
        src/Slic3r/App/Plater/PaintOnSeamsGizmo.cpp
        include/Slic3r/App/Plater/PaintOnSeamsDialog.hpp
        src/Slic3r/App/Plater/PaintOnSeamsDialog.cpp
        include/Slic3r/App/Plater/PaintOnFuzzySkinGizmo.hpp
        src/Slic3r/App/Plater/PaintOnFuzzySkinGizmo.cpp
        include/Slic3r/App/Plater/PaintOnFuzzySkinDialog.hpp
        src/Slic3r/App/Plater/PaintOnFuzzySkinDialog.cpp
        include/Slic3r/App/Plater/MultiMaterialPaintingGizmo.hpp
        src/Slic3r/App/Plater/MultiMaterialPaintingGizmo.cpp
        include/Slic3r/App/Plater/MultiMaterialPaintingDialog.hpp
        src/Slic3r/App/Plater/MultiMaterialPaintingDialog.cpp
        include/Slic3r/App/Plater/LayerHeightGizmoHelper.hpp
        src/Slic3r/App/Plater/LayerHeightGizmoHelper.cpp
        include/Slic3r/App/Plater/VariableLayerHeightGizmo.hpp
        src/Slic3r/App/Plater/VariableLayerHeightGizmo.cpp
        include/Slic3r/App/Plater/VariableLayerHeightDialog.hpp
        src/Slic3r/App/Plater/VariableLayerHeightDialog.cpp
        include/Slic3r/App/Plater/HeightRangeNodeTag.hpp
        include/Slic3r/App/Plater/HeightRangeGizmo.hpp
        src/Slic3r/App/Plater/HeightRangeGizmo.cpp
        include/Slic3r/App/Plater/HeightRangeDialog.hpp
        src/Slic3r/App/Plater/HeightRangeDialog.cpp
        include/Slic3r/App/Plater/HeightRangeRow.hpp
        src/Slic3r/App/Plater/HeightRangeRow.cpp
        include/Slic3r/App/Plater/LayerRangeSettingsDialog.hpp
        src/Slic3r/App/Plater/LayerRangeSettingsDialog.cpp
        include/Slic3r/App/Plater/MMPaintingColorDropdowns.hpp
        include/Slic3r/App/Plater/MMPaintedVolumeRendering.hpp
        src/Slic3r/App/Plater/MMPaintedVolumeRendering.cpp
        include/Slic3r/App/Plater/MMPaintingUtils.hpp
        include/Slic3r/App/Plater/MMPaintingColorSelector.hpp
        src/Slic3r/App/Plater/MMPaintingColorSelector.cpp
        include/Slic3r/App/Plater/HeightRangeButton.hpp
        src/Slic3r/App/Plater/HeightRangeButton.cpp
        include/Slic3r/App/Plater/GizmoWindow.hpp
        src/Slic3r/App/Plater/GizmoWindow.cpp
        include/Slic3r/App/Plater/GizmoWindowWithLeftSidePanel.hpp
        src/Slic3r/App/Plater/GizmoWindowWithLeftSidePanel.cpp
        include/Slic3r/App/Plater/GizmoHelpFactory.hpp
        src/Slic3r/App/Plater/GizmoHelpFactory.cpp
        include/Slic3r/App/Plater/KeyIcon.hpp
        src/Slic3r/App/Plater/KeyIcon.cpp
        include/Slic3r/App/Plater/LayerHeightProfileControl.hpp
        src/Slic3r/App/Plater/LayerHeightProfileControl.cpp
        include/Slic3r/App/Plater/VariableLayerHeightControl.hpp
        src/Slic3r/App/Plater/VariableLayerHeightControl.cpp
        include/Slic3r/App/Plater/HeightRangeControl.hpp
        src/Slic3r/App/Plater/HeightRangeControl.cpp

        include/Slic3r/App/Plater/DialogUtils.hpp
        include/Slic3r/App/Scene/EmbossCreate.hpp
        include/Slic3r/App/Plater/TextGizmo.hpp
        include/Slic3r/App/Plater/TextDialog.hpp
        include/Slic3r/App/Plater/AlignmentButtons.hpp
        src/Slic3r/App/Plater/AlignmentButtons.cpp
        include/Slic3r/App/Plater/SvgGizmo.hpp
        include/Slic3r/App/Plater/SvgDialog.hpp

        src/Slic3r/App/Scene/EmbossCreate.cpp
        src/Slic3r/App/Plater/SvgGizmo.cpp
        src/Slic3r/App/Plater/SvgDialog.cpp
        src/Slic3r/App/Plater/TextGizmo.cpp
        src/Slic3r/App/Plater/TextDialog.cpp

        include/Slic3r/App/Plater/CutGizmo.hpp
        src/Slic3r/App/Plater/CutGizmo.cpp
        include/Slic3r/App/Plater/CutDialog.hpp
        src/Slic3r/App/Plater/CutDialog.cpp
        include/Slic3r/App/Plater/CutPartSelection.hpp
        src/Slic3r/App/Plater/CutPartSelection.cpp
        include/Slic3r/App/Plater/MeasureGizmo.hpp
        src/Slic3r/App/Plater/MeasureGizmo.cpp
        include/Slic3r/App/Plater/MeasureGizmoHelper.hpp
        include/Slic3r/App/Plater/MeasureDialog.hpp
        src/Slic3r/App/Plater/MeasureDialog.cpp
        include/Slic3r/App/Plater/ThumbnailRenderer.hpp
        src/Slic3r/App/Plater/ThumbnailRenderer.cpp
        include/Slic3r/App/Plater/IBedVisuallyChangedListener.hpp
        include/Slic3r/App/Plater/BedThumbnailTextureRequest.hpp
        include/Slic3r/App/Plater/ScopedThumbnailSceneCustomizerBase.hpp
        src/Slic3r/App/Plater/ScopedThumbnailSceneCustomizerBase.cpp
        include/Slic3r/App/Plater/ScopedBedThumbnailSceneCustomizer.hpp
        src/Slic3r/App/Plater/ScopedBedThumbnailSceneCustomizer.cpp
        include/Slic3r/App/Plater/Scoped3mfThumbnailSceneCustomizer.hpp
        src/Slic3r/App/Plater/Scoped3mfThumbnailSceneCustomizer.cpp
        include/Slic3r/App/Plater/ScopedGCodeThumbnailSceneCustomizer.hpp
        src/Slic3r/App/Plater/ScopedGCodeThumbnailSceneCustomizer.cpp
        include/Slic3r/App/Plater/BedThumbnailTexture.hpp
        include/Slic3r/App/Plater/ThumbnailImageGenerator.hpp
        src/Slic3r/App/Plater/ThumbnailImageGenerator.cpp
        include/Slic3r/App/Plater/SurfaceMesh.hpp
        include/Slic3r/App/Plater/MeasureUtils.hpp
        include/Slic3r/App/Plater/Measure.hpp
        src/Slic3r/App/Plater/Measure.cpp
        include/Slic3r/App/Plater/SinkingContours.hpp
        src/Slic3r/App/Plater/SinkingContours.cpp
        include/Slic3r/App/Plater/SinkingContoursHelper.hpp
        include/Slic3r/App/Plater/PlaterGizmosHelper.hpp
        src/Slic3r/App/Plater/PlaterGizmosHelper.cpp
        include/Slic3r/App/Plater/PlaterScenePresenterProjectContext.hpp
        src/Slic3r/App/Plater/PlaterScenePresenterProjectContext.cpp
        include/Slic3r/App/Plater/RectangleSelectionPicker.hpp
        src/Slic3r/App/Plater/RectangleSelectionPicker.cpp

        include/Slic3r/App/View/IPanelView.hpp

        include/Slic3r/App/Preview/PreviewRenderModule.hpp
        src/Slic3r/App/Preview/PreviewRenderModule.cpp
        include/Slic3r/App/Preview/IGCodeViewControl.hpp
        include/Slic3r/App/Preview/PreviewCameraGizmo.hpp
        include/Slic3r/App/Preview/PreviewScenePresenter.hpp
        src/Slic3r/App/Preview/PreviewScenePresenter.cpp
        include/Slic3r/App/Preview/PreviewSceneLayer.hpp
        include/Slic3r/App/Preview/PreviewSceneRenderCustomizer.hpp
        src/Slic3r/App/Preview/PreviewSceneRenderCustomizer.cpp
        include/Slic3r/App/Preview/PreviewRenderLayout.hpp
        src/Slic3r/App/Preview/PreviewRenderLayout.cpp
        include/Slic3r/App/Preview/SidebarAutoReslice.hpp
        src/Slic3r/App/Preview/SidebarAutoReslice.cpp
        include/Slic3r/App/Preview/SidebarPreviewActionButtons.hpp
        src/Slic3r/App/Preview/SidebarPreviewActionButtons.cpp

        include/Slic3r/App/MultiSelections.hpp
        src/Slic3r/App/MultiSelections.cpp
        include/Slic3r/App/ObjectListWindow.hpp
        src/Slic3r/App/ObjectListWindow.cpp
        include/Slic3r/App/CubeView.hpp
        src/Slic3r/App/CubeView.cpp
        include/Slic3r/App/SidebarBed.hpp
        src/Slic3r/App/SidebarBed.cpp
        include/Slic3r/App/ExtruderListDialog.hpp
        src/Slic3r/App/ExtruderListDialog.cpp
        include/Slic3r/App/ExtruderListForm.hpp
        src/Slic3r/App/ExtruderListForm.cpp
        include/Slic3r/App/ExtruderMergeDialog.hpp
        src/Slic3r/App/ExtruderMergeDialog.cpp
        include/Slic3r/App/SidebarPrint.hpp
        src/Slic3r/App/SidebarPrint.cpp
        include/Slic3r/App/SidebarObject.hpp
        src/Slic3r/App/SidebarObject.cpp
        include/Slic3r/App/SidebarActionButtons.hpp
        src/Slic3r/App/SidebarActionButtons.cpp
        include/Slic3r/App/LightSetting.hpp
        src/Slic3r/App/LightSetting.cpp
        include/Slic3r/App/IDialogManager.hpp
        include/Slic3r/App/DirtyCategoryList.hpp
        include/Slic3r/App/PrintSettingsDialog.hpp
        src/Slic3r/App/PrintSettingsDialog.cpp
        include/Slic3r/App/PrintModeDialog.hpp
        src/Slic3r/App/PrintModeDialog.cpp
        include/Slic3r/App/PrinterSettingsDialog.hpp
        src/Slic3r/App/PrinterSettingsDialog.cpp
        include/Slic3r/App/PrinterAdvancedSettingsDialog.hpp
        src/Slic3r/App/PrinterAdvancedSettingsDialog.cpp
        include/Slic3r/App/PhysicalPrinterSettingsButton.hpp
        src/Slic3r/App/PhysicalPrinterSettingsButton.cpp
        include/Slic3r/App/LogicalPrinterSettingsButton.hpp
        src/Slic3r/App/LogicalPrinterSettingsButton.cpp
        include/Slic3r/App/PrinterSettingsButton.hpp
        src/Slic3r/App/PrinterSettingsButton.cpp
        include/Slic3r/App/PrinterAddDialog.hpp
        src/Slic3r/App/PrinterAddDialog.cpp
        include/Slic3r/App/PresetUpdater/PresetUpdaterActivityReporter.hpp
        src/Slic3r/App/PresetUpdater/PresetUpdaterActivityReporter.cpp
        include/Slic3r/App/PresetUpdater/PresetUpdaterStatusNotification.hpp
        src/Slic3r/App/PresetUpdater/PresetUpdaterStatusNotification.cpp
        include/Slic3r/App/PresetUpdater/PresetUpdaterInstallNotification.hpp
        src/Slic3r/App/PresetUpdater/PresetUpdaterInstallNotification.cpp
        include/Slic3r/App/AppVersion/AppVersionNotifier.hpp
        src/Slic3r/App/AppVersion/AppVersionNotifier.cpp
        include/Slic3r/App/PresetUpdater/PresetUpdaterProblemNotification.hpp
        src/Slic3r/App/PresetUpdater/PresetUpdaterProblemNotification.cpp
        include/Slic3r/App/PresetUpdater/PresetUpdaterController.hpp
        src/Slic3r/App/PresetUpdater/PresetUpdaterController.cpp
        include/Slic3r/App/PresetUpdater/PresetUpdaterDialog.hpp
        src/Slic3r/App/PresetUpdater/PresetUpdaterDialog.cpp
        include/Slic3r/App/PresetUpdater/PresetUpdaterSourceRow.hpp
        src/Slic3r/App/PresetUpdater/PresetUpdaterSourceRow.cpp
        include/Slic3r/App/PresetUpdater/PresetUpdaterVendorRow.hpp
        src/Slic3r/App/PresetUpdater/PresetUpdaterVendorRow.cpp
        include/Slic3r/App/ColorMix/ColorMixUtils.hpp
        src/Slic3r/App/ColorMix/ColorMixUtils.cpp
        include/Slic3r/App/ColorMix/ColorMixRecipeRow.hpp
        src/Slic3r/App/ColorMix/ColorMixRecipeRow.cpp
        include/Slic3r/App/ColorMix/BarycentricRatioPicker.hpp
        src/Slic3r/App/ColorMix/BarycentricRatioPicker.cpp
        include/Slic3r/App/ColorMix/BlendRatioBar.hpp
        src/Slic3r/App/ColorMix/BlendRatioBar.cpp
        include/Slic3r/App/ColorMix/LayerSequenceBar.hpp
        src/Slic3r/App/ColorMix/LayerSequenceBar.cpp
        include/Slic3r/App/ColorMix/ExtruderFilterButton.hpp
        src/Slic3r/App/ColorMix/ExtruderFilterButton.cpp
        include/Slic3r/App/ColorMix/BlendRecipeTile.hpp
        src/Slic3r/App/ColorMix/BlendRecipeTile.cpp
        include/Slic3r/App/ColorMix/BlendPresetSortFilter.hpp
        src/Slic3r/App/ColorMix/BlendPresetSortFilter.cpp
        include/Slic3r/App/ColorMix/ColorMixDialog.hpp
        src/Slic3r/App/ColorMix/ColorMixDialog.cpp
        include/Slic3r/App/SidebarToolHeadRow.hpp
        src/Slic3r/App/SidebarToolHeadRow.cpp
        include/Slic3r/App/PrinterNozzleRow.hpp
        src/Slic3r/App/PrinterNozzleRow.cpp
        include/Slic3r/App/StatusIndicator.hpp
        src/Slic3r/App/StatusIndicator.cpp
        include/Slic3r/App/Search.hpp
        src/Slic3r/App/Search.cpp
        include/Slic3r/App/OverrideItemRow.hpp
        include/Slic3r/App/OverrideOptionGroup.hpp
        src/Slic3r/App/OverrideItemRow.cpp
        src/Slic3r/App/OverrideOptionGroup.cpp
        include/Slic3r/App/ObjectConfigItem.hpp
        src/Slic3r/App/ObjectConfigItem.cpp
        include/Slic3r/App/OverrideSettingsDialog.hpp
        src/Slic3r/App/OverrideSettingsDialog.cpp
        include/Slic3r/App/OverridablePreviewSubcategoryItem.hpp
        src/Slic3r/App/OverridablePreviewSubcategoryItem.cpp
        include/Slic3r/App/PrintToolFavoritesOptionGroup.hpp
        src/Slic3r/App/PrintToolFavoritesOptionGroup.cpp
        src/Slic3r/App/WipeTowerSettings.hpp
        src/Slic3r/App/WipeTowerSettings.cpp
        include/Slic3r/App/OverrideCategoryButton.hpp
        src/Slic3r/App/OverrideCategoryButton.cpp
        include/Slic3r/App/OverrideItemPreviewRow.hpp
        src/Slic3r/App/OverrideItemPreviewRow.cpp
        include/Slic3r/App/RenderModuleHelper.hpp
        src/Slic3r/App/RenderModuleHelper.cpp
        include/Slic3r/App/DialogNavigation.hpp
        src/Slic3r/App/DialogNavigation.cpp
        include/Slic3r/App/LeftBarTabs.hpp
        include/Slic3r/App/SearchBar.hpp
        src/Slic3r/App/SearchBar.cpp
        include/Slic3r/App/SearchPopup.hpp
        src/Slic3r/App/SearchPopup.cpp
        include/Slic3r/App/SearchObservableList.hpp
        src/Slic3r/App/SearchObservableList.cpp
        include/Slic3r/App/SearchResultRow.hpp
        src/Slic3r/App/SearchResultRow.cpp
        include/Slic3r/App/ConfigSettingsDialog.hpp
        src/Slic3r/App/ConfigSettingsDialog.cpp
        include/Slic3r/App/PreferencesDialog.hpp
        src/Slic3r/App/PreferencesDialog.cpp
        include/Slic3r/App/NumberEntryDialog.hpp
        src/Slic3r/App/NumberEntryDialog.cpp
        include/Slic3r/App/Mouse3D/Mouse3DController.hpp
        src/Slic3r/App/Mouse3D/Mouse3DController.cpp
        include/Slic3r/App/InvalidDataDialog.hpp
        src/Slic3r/App/InvalidDataDialog.cpp
        include/Slic3r/App/EffectiveValuesDialog.hpp
        src/Slic3r/App/EffectiveValuesDialog.cpp
        include/Slic3r/App/SidebarStackLayout.hpp
        src/Slic3r/App/SidebarStackLayout.cpp
        include/Slic3r/App/CurrentPresetLabel.hpp
        src/Slic3r/App/CurrentPresetLabel.cpp
        include/Slic3r/App/UserPresetRemoval.hpp
        src/Slic3r/App/UserPresetRemoval.cpp
        include/Slic3r/App/IConfigNavigable.hpp
        include/Slic3r/App/PrintMetadataSettings.hpp
        src/Slic3r/App/PrintMetadataSettings.cpp
        include/Slic3r/App/Theme.hpp
        src/Slic3r/App/Theme.cpp
        include/Slic3r/App/ExtruderIcon.hpp
        src/Slic3r/App/ExtruderIcon.cpp
        include/Slic3r/App/PhysicalPrinterForm.hpp
        src/Slic3r/App/PhysicalPrinterForm.cpp
        include/Slic3r/App/WelcomeDialog.hpp
        src/Slic3r/App/WelcomeDialog.cpp
        src/Slic3r/App/WarningPanel.cpp
        include/Slic3r/App/WarningPanel.hpp
        src/Slic3r/App/TopBar.cpp
        include/Slic3r/App/TopBar.hpp
        src/Slic3r/App/MenuCommandRegistrar.cpp
        include/Slic3r/App/MenuCommandRegistrar.hpp
        src/Slic3r/App/OpenBrowser.cpp
        include/Slic3r/App/OpenBrowser.hpp
        include/Slic3r/App/PageEntryButton.hpp
        src/Slic3r/App/PageEntryButton.cpp
        include/Slic3r/App/AbstractSettingsDialog.hpp
        src/Slic3r/App/AbstractSettingsDialog.cpp
        src/Slic3r/App/ProjectButton.cpp
        include/Slic3r/App/ProjectButton.hpp

        include/Slic3r/App/Material/MaterialSettingsDialog.hpp
        src/Slic3r/App/Material/MaterialSettingsDialog.cpp
        include/Slic3r/App/Material/MaterialSettingsButton.hpp
        src/Slic3r/App/Material/MaterialSettingsButton.cpp
        src/Slic3r/App/Material/MaterialSelectionDialog.cpp
        include/Slic3r/App/Material/MaterialSelectionDialog.hpp
        include/Slic3r/App/Material/MaterialSelectionRow.hpp
        src/Slic3r/App/Material/MaterialSelectionRow.cpp
        include/Slic3r/App/Material/MaterialSpoolSelectionRow.hpp
        src/Slic3r/App/Material/MaterialSpoolSelectionRow.cpp

        include/Slic3r/App/Config/ConfigItemTextField.hpp
        src/Slic3r/App/Config/ConfigItemTextField.cpp
        include/Slic3r/App/Config/ConfigItemCheckBox.hpp
        src/Slic3r/App/Config/ConfigItemCheckBox.cpp
        include/Slic3r/App/Config/ConfigItemComboBox.hpp
        src/Slic3r/App/Config/ConfigItemComboBox.cpp
        include/Slic3r/App/Config/ConfigItemColorPicker.hpp
        include/Slic3r/App/Config/ConfigItemPoints.hpp
        src/Slic3r/App/Config/ConfigItemColorPicker.cpp
        src/Slic3r/App/Config/ConfigItemPoints.cpp
        src/Slic3r/App/Config/ConfigItemTextFields.cpp
        include/Slic3r/App/Config/ConfigItemTextFields.hpp
        include/Slic3r/App/Config/ConfigItemSpinBox.hpp
        src/Slic3r/App/Config/ConfigItemSpinBox.cpp
        include/Slic3r/App/Config/ObservableCategorizer.hpp
        include/Slic3r/App/Config/CategoryPageTransformer.hpp
        src/Slic3r/App/Config/CategoryPageTransformer.cpp
        src/Slic3r/App/Config/ObservableCategorizer.cpp
        include/Slic3r/App/Config/CategoryUtils.hpp
        src/Slic3r/App/Config/CategoryUtils.cpp
        include/Slic3r/App/Config/ConfigItemSpinBoxes.hpp
        include/Slic3r/App/Config/ConfigItemComboBoxes.hpp
        src/Slic3r/App/Config/ConfigItemSpinBoxes.cpp
        src/Slic3r/App/Config/ConfigItemComboBoxes.cpp
        include/Slic3r/App/Config/ConfigItemCheckBoxes.hpp
        src/Slic3r/App/Config/ConfigItemCheckBoxes.cpp
        include/Slic3r/App/Config/ConfigItemLabels.hpp
        src/Slic3r/App/Config/ConfigItemLabels.cpp
        include/Slic3r/App/Config/ConfigItemControl.hpp
        src/Slic3r/App/Config/ConfigItemControl.cpp
        include/Slic3r/App/Config/ObservableOverrideCategorizer.hpp
        src/Slic3r/App/Config/ObservableOverrideCategorizer.cpp
        include/Slic3r/App/Config/ConfigItemSubstitutions.hpp
        src/Slic3r/App/Config/ConfigItemSubstitutions.cpp
        include/Slic3r/App/Config/ConfigItemExtruderSelection.hpp
        src/Slic3r/App/Config/ConfigItemExtruderSelection.cpp
        include/Slic3r/App/Config/ConfigItemRammingParams.hpp
        src/Slic3r/App/Config/ConfigItemRammingParams.cpp
        include/Slic3r/App/Config/ConfigItemLanguageSelection.hpp
        src/Slic3r/App/Config/ConfigItemLanguageSelection.cpp
        include/Slic3r/App/Config/ConfigItemFilePicker.hpp
        src/Slic3r/App/Config/ConfigItemFilePicker.cpp
        include/Slic3r/App/Config/ConfigItemBedShape.hpp
        src/Slic3r/App/Config/ConfigItemBedShape.cpp
        include/Slic3r/App/Config/BedShapePreview.hpp
        src/Slic3r/App/Config/BedShapePreview.cpp
        include/Slic3r/App/Config/ConfigItemUtils.hpp
        src/Slic3r/App/Config/ConfigItemUtils.cpp
        include/Slic3r/App/Config/PrintToolRowButton.hpp
        src/Slic3r/App/Config/PrintToolRowButton.cpp
        include/Slic3r/App/Config/ToolRowControl.hpp
        src/Slic3r/App/Config/ToolRowControl.cpp
        include/Slic3r/App/Config/ToolRowOverride.hpp
        src/Slic3r/App/Config/ToolRowOverride.cpp
        include/Slic3r/App/Config/PrintToolSubcategoryListView.hpp
        include/Slic3r/App/Config/PrintToolSubcategoryItem.hpp
        src/Slic3r/App/Config/PrintToolSubcategoryItem.cpp
        src/Slic3r/App/Config/PrintToolSubcategoryListView.cpp
        include/Slic3r/App/Config/PrintToolRowItem.hpp
        src/Slic3r/App/Config/PrintToolRowItem.cpp
        include/Slic3r/App/Config/PrintToolFavoritesItem.hpp
        src/Slic3r/App/Config/PrintToolFavoritesItem.cpp
        include/Slic3r/App/Config/FavoriteButton.hpp
        src/Slic3r/App/Config/FavoriteButton.cpp
        include/Slic3r/App/Config/ConfigItemPreview.hpp
        src/Slic3r/App/Config/ConfigItemPreview.cpp
        include/Slic3r/App/Config/OverridableSubcategoryListView.hpp
        src/Slic3r/App/Config/OverridableSubcategoryListView.cpp
        include/Slic3r/App/Config/OverridableSubcategoryItem.hpp
        src/Slic3r/App/Config/OverridableSubcategoryItem.cpp
        src/Slic3r/App/Config/OverridableConfigRowItem.cpp
        include/Slic3r/App/Config/OverridableConfigRowItem.hpp
        src/Slic3r/App/Config/OverridableConfigRowItems.cpp
        include/Slic3r/App/Config/OverridableConfigRowItems.hpp
        include/Slic3r/App/Config/ConfigSubcategoryListView.hpp
        src/Slic3r/App/Config/ConfigSubcategoryListView.cpp
        include/Slic3r/App/Config/ConfigSubcategoryItem.hpp
        src/Slic3r/App/Config/ConfigSubcategoryItem.cpp
        include/Slic3r/App/Config/ConfigRowItemLabel.hpp
        src/Slic3r/App/Config/ConfigRowItemLabel.cpp
        include/Slic3r/App/Config/ConfigRowItem.hpp
        src/Slic3r/App/Config/ConfigRowItem.cpp
        include/Slic3r/App/Config/ConfigItemContextRowItem.hpp
        src/Slic3r/App/Config/ConfigItemContextRowItem.cpp
        include/Slic3r/App/Config/ConfigRowItems.hpp
        src/Slic3r/App/Config/ConfigRowItems.cpp
        src/Slic3r/App/Config/ExplanationContainer.cpp
        include/Slic3r/App/Config/ExplanationContainer.hpp
        src/Slic3r/App/Config/ConfigItemUnitPercentage.cpp
        include/Slic3r/App/Config/ConfigItemUnitPercentage.hpp

        include/Slic3r/App/ThumbnailStore.hpp
        src/Slic3r/App/ThumbnailStore.cpp
        include/Slic3r/App/ThumbnailStoreUpdater.hpp
        src/Slic3r/App/ThumbnailStoreUpdater.cpp
        
        include/Slic3r/App/Browser/BrowserLogicCommand.hpp
        include/Slic3r/App/Browser/BrowserCookie.hpp
        include/Slic3r/App/Browser/AbstractBrowserLogicCommandHandler.hpp
        include/Slic3r/App/Browser/AbstractBrowserLogic.hpp
        include/Slic3r/App/Browser/AbstractUploadBrowserLogic.hpp
        include/Slic3r/App/Browser/BrowserLogicLogIn.hpp
        src/Slic3r/App/Browser/BrowserLogicLogIn.cpp
        include/Slic3r/App/Browser/BrowserLogicConnectSelect.hpp
        src/Slic3r/App/Browser/BrowserLogicConnectSelect.cpp
        include/Slic3r/App/Browser/AbstractConnectRequestHandler.hpp
        src/Slic3r/App/Browser/AbstractConnectRequestHandler.cpp
        src/Slic3r/App/Browser/BrowserCookie.cpp
        include/Slic3r/App/Browser/ConnectPageAuth.hpp
        src/Slic3r/App/Browser/ConnectPageAuth.cpp
        include/Slic3r/App/Browser/ConnectNavigationLock.hpp
        src/Slic3r/App/Browser/ConnectNavigationLock.cpp
        include/Slic3r/App/Browser/AbstractConnectPageLogic.hpp
        src/Slic3r/App/Browser/AbstractConnectPageLogic.cpp
        include/Slic3r/App/Browser/WebNotification.hpp
        src/Slic3r/App/Browser/WebNotification.cpp
        include/Slic3r/App/Browser/BrowserLogicConnectPage.hpp
        src/Slic3r/App/Browser/BrowserLogicConnectPage.cpp
        include/Slic3r/App/Browser/BrowserLogicConnectLocalPage.hpp
        src/Slic3r/App/Browser/BrowserLogicConnectLocalPage.cpp
        include/Slic3r/App/Browser/ConnectServiceSwitch.hpp
        src/Slic3r/App/Browser/ConnectServiceSwitch.cpp
        include/Slic3r/App/Browser/BrowserLogicPrintables.hpp
        src/Slic3r/App/Browser/BrowserLogicPrintables.cpp
        include/Slic3r/App/Browser/BrowserLogicLogInRedirect.hpp
        src/Slic3r/App/Browser/BrowserLogicLogInRedirect.cpp
        include/Slic3r/App/Browser/BrowserLogicConnectLocalLogIn.hpp
        src/Slic3r/App/Browser/BrowserLogicConnectLocalLogIn.cpp
        include/Slic3r/App/Browser/ConnectLocalSetupLogic.hpp
        src/Slic3r/App/Browser/ConnectLocalSetupLogic.cpp
        include/Slic3r/App/Browser/BrowserLogicPrintablesToConnect.hpp
        src/Slic3r/App/Browser/BrowserLogicPrintablesToConnect.cpp
        include/Slic3r/App/Browser/BrowserLogicPhysicalPrinter.hpp
        src/Slic3r/App/Browser/BrowserLogicPhysicalPrinter.cpp
        include/Slic3r/App/Browser/BrowserLogicPluginMarketplace.hpp
        src/Slic3r/App/Browser/BrowserLogicPluginMarketplace.cpp
        
        src/Slic3r/App/Scene/Scene.cpp
        include/Slic3r/App/Scene/Scene.hpp
        src/Slic3r/App/Scene/Node.cpp
        include/Slic3r/App/Scene/Node.hpp
        include/Slic3r/App/Scene/SceneNodeTag.hpp
        include/Slic3r/App/Scene/IRenderLayerObject.hpp
        include/Slic3r/App/Scene/IRenderNodeComponent.hpp
        include/Slic3r/App/Scene/CameraProjectionParameters.hpp
        include/Slic3r/App/Scene/Camera.hpp
        src/Slic3r/App/Scene/Camera.cpp
        include/Slic3r/App/Scene/CameraHelper.hpp
        src/Slic3r/App/Scene/CameraHelper.cpp
        include/Slic3r/App/Scene/Transform.hpp
        src/Slic3r/App/Scene/MeshRenderNodeComponent.cpp
        include/Slic3r/App/Scene/MeshRenderNodeComponent.hpp
        src/Slic3r/App/Scene/InstancedMeshRenderNodeComponent.cpp
        include/Slic3r/App/Scene/InstancedMeshRenderNodeComponent.hpp
        src/Slic3r/App/Scene/VertexPulledRenderNodeComponent.cpp
        include/Slic3r/App/Scene/VertexPulledRenderNodeComponent.hpp
        include/Slic3r/App/Scene/NodeBuilder.hpp
        src/Slic3r/App/Scene/NodeBuilder.cpp
        include/Slic3r/App/Scene/IRaycastNodeComponent.hpp
        include/Slic3r/App/Scene/AabbRaycastNodeComponent.hpp
        src/Slic3r/App/Scene/AabbRaycastNodeComponent.cpp
        include/Slic3r/App/Scene/Ray.hpp
        src/Slic3r/App/Scene/Ray.cpp
        include/Slic3r/App/Scene/NodeVisitorTypes.hpp
        include/Slic3r/App/Scene/NodeVisitor.hpp
        src/Slic3r/App/Scene/NodeVisitor.cpp
        include/Slic3r/App/Scene/CameraTrackballController.hpp
        src/Slic3r/App/Scene/CameraTrackballController.cpp
        include/Slic3r/App/Scene/IImguiRenderNodeComponent.hpp
        include/Slic3r/App/Scene/INodeTransformModifier.hpp
        include/Slic3r/App/Scene/ScreenSpaceSizedTransformModifier.hpp
        src/Slic3r/App/Scene/ScreenSpaceSizedTransformModifier.cpp
        include/Slic3r/App/Scene/SceneChangeSession.hpp
        src/Slic3r/App/Scene/SceneChangeSession.cpp
        include/Slic3r/App/Scene/Plane.hpp
        src/Slic3r/App/Scene/Plane.cpp
        include/Slic3r/App/Scene/Frustum.hpp
        src/Slic3r/App/Scene/Frustum.cpp
        include/Slic3r/App/Scene/PickerFrustum.hpp
        src/Slic3r/App/Scene/PickerFrustum.cpp
        include/Slic3r/App/Scene/IGizmo.hpp
        src/Slic3r/App/Scene/IGizmo.cpp
        include/Slic3r/App/Scene/GizmoEventContext.hpp
        include/Slic3r/App/Scene/GizmoKeyEventContext.hpp
        include/Slic3r/App/Scene/AbstractCameraGizmo.hpp
        src/Slic3r/App/Scene/AbstractCameraGizmo.cpp
        include/Slic3r/App/Scene/IGizmoController.hpp
        include/Slic3r/App/Scene/GizmoManager.hpp
        src/Slic3r/App/Scene/GizmoManager.cpp
        include/Slic3r/App/Scene/GizmoCommandRegistry.hpp
        src/Slic3r/App/Scene/GizmoCommandRegistry.cpp
        include/Slic3r/App/Scene/MouseDragDetector.hpp
        src/Slic3r/App/Scene/MouseDragDetector.cpp
        include/Slic3r/App/Scene/MouseBindingScheme.hpp
        src/Slic3r/App/Scene/MouseBindingScheme.cpp
        include/Slic3r/App/Scene/ClickDetector.hpp
        src/Slic3r/App/Scene/ClickDetector.cpp
        include/Slic3r/App/Scene/GeometryDataFactory.hpp
        src/Slic3r/App/Scene/GeometryDataFactory.cpp
        include/Slic3r/App/Scene/ISceneProvider.hpp
        include/Slic3r/App/Scene/IProjectSceneProvider.hpp
        include/Slic3r/App/Scene/IViewControl.hpp
        include/Slic3r/App/Scene/ScenePresenterProjectContext.hpp
        src/Slic3r/App/Scene/ScenePresenterProjectContext.cpp
        include/Slic3r/App/Scene/ScenePresenterBase.hpp
        src/Slic3r/App/Scene/ScenePresenterBase.cpp
        src/Slic3r/App/Scene/Lights.cpp
        include/Slic3r/App/Scene/Lights.hpp
        include/Slic3r/App/Scene/LightingHelper.hpp
        src/Slic3r/App/Scene/LightingHelper.cpp
        include/Slic3r/App/Scene/PrintVolumeData.hpp
        src/Slic3r/App/Scene/PrintVolumeData.cpp
        include/Slic3r/App/Scene/BedNodeBuilder.hpp
        src/Slic3r/App/Scene/BedNodeBuilder.cpp
        include/Slic3r/App/Scene/OBBNodeHelper.hpp
        src/Slic3r/App/Scene/OBBNodeHelper.cpp
        include/Slic3r/App/Scene/BedNodeTag.hpp
        include/Slic3r/App/Scene/BedMaterials.hpp
        src/Slic3r/App/Scene/BedMaterials.cpp
        include/Slic3r/App/Scene/BedRenderHelper.hpp
        src/Slic3r/App/Scene/BedRenderHelper.cpp
        include/Slic3r/App/Scene/BedRenderUpdater.hpp
        src/Slic3r/App/Scene/BedRenderUpdater.cpp
        include/Slic3r/App/Scene/BedError.hpp
        src/Slic3r/App/Scene/BedError.cpp
        include/Slic3r/App/Scene/AuxiliaryElementId.hpp
        include/Slic3r/App/Scene/ISceneChangedListener.hpp
        include/Slic3r/App/Scene/GraphicsSettings.hpp
        src/Slic3r/App/Scene/GraphicsSettings.cpp
        include/Slic3r/App/Scene/TextureUnits.hpp
        include/Slic3r/App/Scene/CameraFrustumUpdater.hpp
        src/Slic3r/App/Scene/CameraFrustumUpdater.cpp
        include/Slic3r/App/Scene/Clipper.hpp
        src/Slic3r/App/Scene/Clipper.cpp
        include/Slic3r/App/Scene/ClipperPresenter.hpp
        include/Slic3r/App/Scene/ClipperPresenterHelper.hpp
        src/Slic3r/App/Scene/ClipperPresenter.cpp
        include/Slic3r/App/Scene/CameraTargetAnimation.hpp
        src/Slic3r/App/Scene/CameraTargetAnimation.cpp
        include/Slic3r/App/Scene/ModelGeometryProvider.hpp
        include/Slic3r/App/Scene/VolumeColor.hpp
        src/Slic3r/App/Scene/VolumeColor.cpp
        include/Slic3r/Biz/Scene/OrientedBoundingBox.hpp
        src/Slic3r/Biz/Scene/OrientedBoundingBox.cpp
        include/Slic3r/App/Plater/ISelectionExtentsChangedListener.hpp
        include/Slic3r/Biz/Scene/SelectionExtents.hpp
        src/Slic3r/Biz/Scene/SelectionExtents.cpp

        include/Slic3r/App/RenderModuleBase.hpp
        src/Slic3r/App/RenderModuleBase.cpp
        include/Slic3r/App/TestRenderModule.hpp
        src/Slic3r/App/TestRenderModule.cpp
        include/Slic3r/App/LoadingRenderModule.hpp
        src/Slic3r/App/LoadingRenderModule.cpp
        src/Slic3r/App/Init.cpp
        include/Slic3r/App/Init.hpp
        include/Slic3r/App/AppServices.hpp
        src/Slic3r/App/AppServices.cpp
        include/Slic3r/App/Wildcards.hpp
        src/Slic3r/App/Wildcards.cpp

        include/Slic3r/Biz/IMessageDialogProvider.hpp
        include/Slic3r/Biz/MainThreadDialogProvider.hpp
        src/Slic3r/Biz/MainThreadDialogProvider.cpp

        src/Slic3r/Biz/I18N/LanguageInfo.cpp
        include/Slic3r/Biz/I18N/LanguageInfo.hpp
        src/Slic3r/Biz/I18N/Translation.cpp
        include/Slic3r/Biz/I18N/Translation.hpp
        src/Slic3r/App/Localization.cpp
        include/Slic3r/App/Localization.hpp
        include/Slic3r/App/ILanguageChangedListener.hpp

        src/Slic3r/App/Navigator.cpp
        include/Slic3r/App/Navigator.hpp
        include/Slic3r/App/MsgBoxHandler.hpp
        src/Slic3r/App/MsgBoxHandler.cpp
        include/Slic3r/App/OpenFiles/OpenFilesDialogModel.hpp
        src/Slic3r/App/OpenFiles/OpenFilesDialogModel.cpp
        include/Slic3r/App/OpenFiles/OpenFilesDialog.hpp
        src/Slic3r/App/OpenFiles/OpenFilesDialog.cpp
        include/Slic3r/App/IMsgBoxProvider.hpp

        include/Slic3r/App/ColorDropdown.hpp
        src/Slic3r/App/ColorDropdown.cpp

        include/Slic3r/App/ToolBar/ToolBar.hpp
        src/Slic3r/App/ToolBar/ToolBar.cpp
        include/Slic3r/App/ToolBar/ToolBarButton.hpp
        src/Slic3r/App/ToolBar/ToolBarButton.cpp
        include/Slic3r/App/ToolBar/ToolBarSwitchButton.hpp
        src/Slic3r/App/ToolBar/ToolBarSwitchButton.cpp

        src/Slic3r/App/Imgui/DoubleSlider.cpp
        include/Slic3r/App/Imgui/DoubleSlider.hpp
        src/Slic3r/App/Imgui/RulerForDoubleSlider.cpp
        include/Slic3r/App/Imgui/RulerForDoubleSlider.hpp
        src/Slic3r/App/Imgui/NavigationCube.cpp
        include/Slic3r/App/Imgui/NavigationCube.hpp

        src/Slic3r/App/Preview/Types.cpp
        include/Slic3r/App/Preview/Types.hpp
        src/Slic3r/App/Preview/FdmViewerWrapper.cpp
        include/Slic3r/App/Preview/FdmViewerWrapper.hpp
        include/Slic3r/App/Preview/FdmViewerWrapperInputData.hpp
        src/Slic3r/App/Preview/SlaViewerWrapper.cpp
        include/Slic3r/App/Preview/SlaViewerWrapper.hpp
        include/Slic3r/App/Preview/SlaViewerWrapperInputData.hpp
        src/Slic3r/App/Preview/DoubleSliderForLayers.cpp
        include/Slic3r/App/Preview/DoubleSliderForLayers.hpp
        src/Slic3r/App/Preview/DoubleSliderForGCode.cpp
        include/Slic3r/App/Preview/DoubleSliderForGCode.hpp
        src/Slic3r/App/Preview/ExtrudersSequence.cpp
        include/Slic3r/App/Preview/ExtrudersSequence.hpp
        src/Slic3r/App/Preview/TickCodeManager.cpp
        include/Slic3r/App/Preview/TickCodeManager.hpp
        src/Slic3r/App/Preview/ActualSpeedPlotter.cpp
        include/Slic3r/App/Preview/ActualSpeedPlotter.hpp
        src/Slic3r/App/Preview/GCodeDisplay.cpp
        include/Slic3r/App/Preview/GCodeDisplay.hpp
        src/Slic3r/App/Preview/GCodeWindow.cpp
        include/Slic3r/App/Preview/GCodeWindow.hpp
        src/Slic3r/App/Preview/Legend.cpp
        include/Slic3r/App/Preview/Legend.hpp
        src/Slic3r/App/Preview/LegendWindow.cpp
        include/Slic3r/App/Preview/LegendWindow.hpp
        src/Slic3r/App/Preview/AbstractViewerWrapper.cpp
        include/Slic3r/App/Preview/AbstractViewerWrapper.hpp

        src/Slic3r/App/AbstractRenderLayout.cpp
        include/Slic3r/App/AbstractRenderLayout.hpp
        include/Slic3r/App/ResourceResolver.hpp
        src/Slic3r/App/ResourceResolver.cpp
        include/Slic3r/App/MenuItemName.hpp
        include/Slic3r/App/MenuItem.hpp
        include/Slic3r/App/UIItemCommand.hpp
        include/Slic3r/App/MenuBuilder.hpp
        src/Slic3r/App/MenuBuilder.cpp
        include/Slic3r/App/ContextMenu.hpp
        src/Slic3r/App/ContextMenu.cpp
        include/Slic3r/App/IMenuUpdatedListener.hpp
        include/Slic3r/App/MenuManager.hpp
        src/Slic3r/App/MenuManager.cpp
        include/Slic3r/App/CommandBindingManager.hpp
        src/Slic3r/App/CommandBindingManager.cpp
        include/Slic3r/App/CrashedProjectsDialog.hpp
        src/Slic3r/App/CrashedProjectsDialog.cpp
        include/Slic3r/App/AboutDialog.hpp
        src/Slic3r/App/AboutDialog.cpp
        src/Slic3r/App/LibraryCopyrights.hpp
        include/Slic3r/App/LoadingProgressDialog.hpp
        src/Slic3r/App/LoadingProgressDialog.cpp
        include/Slic3r/App/ProjectSaver.hpp
        src/Slic3r/App/ProjectSaver.cpp
        include/Slic3r/App/ModalDialog.hpp

        include/Slic3r/App/PopNotification/PopNotificationCenter.hpp
        include/Slic3r/App/PopNotification/PopNotificationData.hpp
        include/Slic3r/App/PopNotification/PopNotificationView.hpp
        include/Slic3r/App/PopNotification/PopNotificationListView.hpp
        include/Slic3r/App/PopNotification/PopNotificationDataVariant.hpp
        include/Slic3r/App/PopNotification/PopNotificationLayout.hpp
        include/Slic3r/App/PopNotification/PopNotificationObservableList.hpp
        src/Slic3r/App/PopNotification/PopNotificationCenter.cpp
        src/Slic3r/App/PopNotification/PopNotificationView.cpp
        src/Slic3r/App/PopNotification/PopNotificationObservableList.cpp

        include/Slic3r/App/ResultExport/ExportPathSelect.hpp
        src/Slic3r/App/ResultExport/ExportPathSelect.cpp
        include/Slic3r/App/ResultExport/ExportActions.hpp
        src/Slic3r/App/ResultExport/ExportActions.cpp
        include/Slic3r/Biz/ResultExport/ExportNameParser.hpp
        src/Slic3r/Biz/ResultExport/ExportNameParser.cpp

        include/Slic3r/App/ConfigModelDump.hpp
        src/Slic3r/App/ConfigModelDump.cpp

        include/Slic3r/Biz/PrintConfigInteractor.hpp
        src/Slic3r/Biz/PrintConfigInteractor.cpp
        include/Slic3r/Biz/ObservableDynamicPrintConfig.hpp
        include/Slic3r/Biz/Observable.hpp
        include/Slic3r/Biz/Plater/ConfigViewModel.hpp
        include/Slic3r/Biz/EffectiveValueStatus.hpp
        src/Slic3r/Biz/EffectiveValueStatus.cpp
        include/Slic3r/Biz/ConfigBoxObservableList.hpp
        include/Slic3r/Biz/OverridableCBIObservableList.hpp
        src/Slic3r/Biz/OverridableCBIObservableList.cpp
        src/Slic3r/Biz/ConfigBoxObservableList.cpp
        include/Slic3r/Biz/ConfigBoxInteractor.hpp
        src/Slic3r/Biz/ConfigBoxInteractor.cpp
        include/Slic3r/Biz/ObservableListSortFilter.hpp
        include/Slic3r/Biz/ObservableListTransformer.hpp
        src/Slic3r/Biz/Utils/CopyFile.cpp
        include/Slic3r/Biz/Utils/CopyFile.hpp
        src/Slic3r/Biz/Utils/PathComponent.cpp
        include/Slic3r/Biz/Utils/PathComponent.hpp
        src/Slic3r/Biz/Utils/LocalPath.cpp
        include/Slic3r/Biz/Utils/LocalPath.hpp
        include/Slic3r/Biz/ObjectSettingsInteractor.hpp
        src/Slic3r/Biz/ObjectSettingsInteractor.cpp
        include/Slic3r/Biz/ObjectSettingsObservableList.hpp
        src/Slic3r/Biz/ObjectSettingsObservableList.cpp
        include/Slic3r/Biz/OverridableConfigBoxObservableList.hpp
        src/Slic3r/Biz/OverridableConfigBoxObservableList.cpp
        include/Slic3r/Biz/OverridableConfigBoxInteractor.hpp
        src/Slic3r/Biz/OverridableConfigBoxInteractor.cpp
        include/Slic3r/Biz/JsonForScript.hpp
        include/Slic3r/Biz/Lifetime.hpp
        include/Slic3r/Biz/MiniZErrorTranslation.hpp
        src/Slic3r/Biz/MiniZErrorTranslation.cpp

        include/Slic3r/Biz/OverrideItem.hpp
        include/Slic3r/Biz/ConfigItemContext.hpp
        src/Slic3r/Biz/Utils/MeshClipper.cpp
        include/Slic3r/Biz/Utils/MeshClipper.hpp
        src/Slic3r/Biz/Utils/CutUtils.cpp
        include/Slic3r/Biz/Utils/CutUtils.hpp
        src/Slic3r/Biz/Utils/Transformation.cpp
        include/Slic3r/Biz/Utils/Transformation.hpp
        src/Slic3r/Biz/Utils/XmlEscape.cpp
        include/Slic3r/Biz/Utils/XmlEscape.hpp

        include/Slic3r/Biz/Scene/SceneInteractor.hpp
        src/Slic3r/Biz/Scene/SceneInteractor.cpp
        include/Slic3r/Biz/Scene/MeshRepairJob.hpp
        src/Slic3r/Biz/Scene/MeshRepairJob.cpp
        include/Slic3r/Biz/Scene/MeshErrors.hpp
        src/Slic3r/Biz/Scene/MeshErrors.cpp
        include/Slic3r/Biz/Scene/Selection.hpp
        src/Slic3r/Biz/Scene/Selection.cpp
        include/Slic3r/Biz/Scene/SceneInteractorProjectContext.hpp
        include/Slic3r/Biz/Scene/BedPlacement.hpp
        src/Slic3r/Biz/Scene/BedPlacement.cpp
        include/Slic3r/Biz/Scene/BedGeometry.hpp
        src/Slic3r/Biz/Scene/BedGeometry.cpp
        include/Slic3r/Biz/Scene/BedTracking.hpp
        src/Slic3r/Biz/Scene/BedTracking.cpp
        src/Slic3r/Biz/Scene/BedFactory.hpp
        src/Slic3r/Biz/Scene/BedFactory.cpp

        include/Slic3r/Biz/IConfigBoxSetter.hpp

        include/Slic3r/Biz/Preset/IPresetChangedListener.hpp
        include/Slic3r/Biz/Preset/IMacroOverridesChangedListener.hpp
        include/Slic3r/Biz/Preset/IConfigInteractor.hpp
        include/Slic3r/Biz/Preset/IPresetVisualGetter.hpp
        include/Slic3r/Biz/Preset/IMatDbLinkChecker.hpp
        include/Slic3r/Biz/Preset/IPrinterChangeAdapter.hpp
        src/Slic3r/Biz/Preset/PresetInteractor.cpp
        include/Slic3r/Biz/Preset/PresetInteractor.hpp
        include/Slic3r/Biz/Preset/PresetInteractorProjectContext.hpp
        src/Slic3r/Biz/Preset/PresetInteractorProjectContext.cpp
        include/Slic3r/Biz/Preset/PresetInteractorConfigContainerContext.hpp
        src/Slic3r/Biz/Preset/PresetInteractorConfigContainerContext.cpp
        include/Slic3r/Biz/Preset/PresetSelectionCheck.hpp
        src/Slic3r/Biz/Preset/PresetSelectionCheck.cpp
        include/Slic3r/Biz/Preset/PresetSelectionConfig.hpp
        src/Slic3r/Biz/Preset/PresetSelectionConfig.cpp
        include/Slic3r/Biz/Preset/PrinterPresetSelector.hpp
        src/Slic3r/Biz/Preset/PrinterPresetSelector.cpp
        include/Slic3r/Biz/Preset/IPrinterPresetSelectorListener.hpp
        include/Slic3r/Biz/Preset/PresetSelectionNames.hpp
        include/Slic3r/Biz/Preset/PresetDiffOperation.hpp
        include/Slic3r/Biz/Preset/PreferredMaterialTypes.hpp
        include/Slic3r/Biz/Preset/IPresetDialogManager.hpp
        include/Slic3r/Biz/Preset/NameValidator.hpp
        src/Slic3r/Biz/Preset/NameValidator.cpp
        include/Slic3r/Biz/Preset/ProjectPresetView.hpp
        src/Slic3r/Biz/Preset/ProjectPresetView.cpp
        #include / Slic3r / Biz / Preset / AbstractConfigManipulation.hpp
        #src / Slic3r / Biz / Preset / AbstractConfigManipulation.cpp

        #include / Slic3r / Biz / Preset / Bundle.hpp
        #src / Slic3r / Biz / Preset / Bundle.cpp


        include/Slic3r/Biz/Preset/IO/BundlePaths.hpp
        src/Slic3r/Biz/Preset/IO/BundlePaths.cpp
        include/Slic3r/Biz/Preset/IO/PresetLoader.hpp
        src/Slic3r/Biz/Preset/IO/PresetLoader.cpp
        include/Slic3r/Biz/Preset/IO/PresetSaver.hpp
        src/Slic3r/Biz/Preset/IO/PresetSaver.cpp
        include/Slic3r/Biz/Preset/IO/HwConfigLoader.hpp
        src/Slic3r/Biz/Preset/IO/HwConfigLoader.cpp
        include/Slic3r/Biz/Preset/IO/PresetMetadataLegacyLoader.hpp
        src/Slic3r/Biz/Preset/IO/PresetMetadataLegacyLoader.cpp
        include/Slic3r/Biz/Preset/IO/BundleLoader.hpp
        src/Slic3r/Biz/Preset/IO/BundleLoader.cpp
        include/Slic3r/Biz/Preset/IO/HwConfigConnectJson.hpp
        src/Slic3r/Biz/Preset/IO/HwConfigConnectJson.cpp
        include/Slic3r/Biz/Preset/IO/PresetSelectionState.hpp
        src/Slic3r/Biz/Preset/IO/PresetSelectionState.cpp
        include/Slic3r/Biz/Preset/HwBundleEvaluator.hpp
        src/Slic3r/Biz/Preset/HwBundleEvaluator.cpp
        include/Slic3r/Biz/CerealUtils.hpp
        src/Slic3r/Biz/Yaml/Yaml.hpp
        src/Slic3r/Biz/Yaml/Yaml.cpp
        src/Slic3r/Biz/Yaml/YamlAdapter.hpp
        src/Slic3r/Biz/Yaml/YamlSlic3rTypes.hpp
        src/Slic3r/Biz/Yaml/YamlSlic3rTypes.cpp
        src/Slic3r/Biz/Preset/IO/PresetYamlDesc.hpp

        include/Slic3r/Biz/PrintModeInteractor.hpp
        src/Slic3r/Biz/PrintModeInteractor.cpp
        include/Slic3r/Biz/Preset/PresetEvalException.hpp
        include/Slic3r/Biz/Preset/PresetEvaluator.hpp
        src/Slic3r/Biz/Preset/PresetEvaluator.cpp
        src/Slic3r/Biz/Preset/PresetCollectionEvaluator.hpp
        src/Slic3r/Biz/Preset/PresetCollectionEvaluator.cpp
        include/Slic3r/Biz/Preset/HwConfigEvaluator.hpp
        src/Slic3r/Biz/Preset/HwConfigEvaluator.cpp
        src/Slic3r/Biz/Preset/ValueMapBuilder.hpp
        src/Slic3r/Biz/Preset/ValueMapBuilder.cpp
        src/Slic3r/Biz/Preset/JsonUtils.hpp
        src/Slic3r/Biz/Preset/JsonUtils.cpp

        include/Slic3r/Biz/ObjectList/ConfigContainerObservableList.hpp
        src/Slic3r/Biz/ObjectList/ConfigContainerObservableList.cpp
        include/Slic3r/Biz/ObjectList/ConfigContainerBedObservableList.hpp
        src/Slic3r/Biz/ObjectList/ConfigContainerBedObservableList.cpp
        include/Slic3r/Biz/ObjectList/ObjectObservableList.hpp
        src/Slic3r/Biz/ObjectList/ObjectObservableList.cpp
        include/Slic3r/Biz/ObjectList/VolumeObservableList.hpp
        src/Slic3r/Biz/ObjectList/VolumeObservableList.cpp
        include/Slic3r/Biz/ObjectList/InstanceObservableList.hpp
        src/Slic3r/Biz/ObjectList/InstanceObservableList.cpp
        include/Slic3r/Biz/ObjectList/ObjectListInteractor.hpp
        src/Slic3r/Biz/ObjectList/ObjectListInteractor.cpp
        include/Slic3r/Biz/ObjectList/ObjectListSelection.hpp
        src/Slic3r/Biz/ObjectList/ObjectListSelection.cpp


        include/Slic3r/Biz/IProjectsChangedListener.hpp
        include/Slic3r/Biz/ISelectedBedInstanceChangedListener.hpp
        include/Slic3r/Biz/ISelectedConfigContainerChangedListener.hpp
        include/Slic3r/Biz/ISelectedProjectChangedListener.hpp
        include/Slic3r/Biz/IConfigContainerListChangedListener.hpp
        src/Slic3r/Biz/ProjectInteractor.cpp
        include/Slic3r/Biz/ProjectInteractor.hpp
        include/Slic3r/Biz/ProjectScoped.hpp
        include/Slic3r/Biz/ObservableProjectList.hpp
        src/Slic3r/Biz/ObservableProjectList.cpp
        src/Slic3r/Biz/Units.cpp
        include/Slic3r/Biz/Units.hpp
        src/Slic3r/Biz/Units.cpp
        include/Slic3r/Biz/Units.hpp
        include/Slic3r/Biz/PrintToolItem.hpp
        src/Slic3r/Biz/PrintToolItem.cpp
        include/Slic3r/Biz/PrintToolConfigBoxInteractor.hpp
        src/Slic3r/Biz/PrintToolConfigBoxInteractor.cpp
        include/Slic3r/Biz/PrintToolConfigObservableList.hpp
        src/Slic3r/Biz/PrintToolConfigObservableList.cpp
        include/Slic3r/Biz/ObservableListSearcher.hpp
        include/Slic3r/Biz/BackupStore.hpp
        src/Slic3r/Biz/BackupStore.cpp
        include/Slic3r/Biz/IBackupStoreListener.hpp

        include/Slic3r/Biz/Slicing/BackgroundProcess.hpp
        include/Slic3r/Biz/Slicing/BackgroundProcessState.hpp
        include/Slic3r/Biz/Slicing/IBackgroundProcessStateListener.hpp
        include/Slic3r/Biz/Slicing/SlicingInteractor.hpp
        src/Slic3r/Biz/Slicing/BackgroundProcess.cpp
        src/Slic3r/Biz/Slicing/SlicingInteractor.cpp

        include/Slic3r/Biz/FDMResultCache.hpp
        src/Slic3r/Biz/FDMResultCache.cpp

        include/Slic3r/Biz/GeneratedSupportPointsCache.hpp
        src/Slic3r/Biz/GeneratedSupportPointsCache.cpp

        include/Slic3r/Biz/StatusCache.hpp
        src/Slic3r/Biz/StatusCache.cpp

        include/Slic3r/Biz/ResultExport/ResultExportInteractor.hpp
        include/Slic3r/Biz/ResultExport/IResultExportBinarizeListener.hpp
        include/Slic3r/Biz/ResultExport/IResultExportListener.hpp
        include/Slic3r/Biz/ResultExport/ResultExportDataFinalizer.hpp
        include/Slic3r/Biz/ResultExport/SLA/SL1.hpp
        include/Slic3r/Biz/ResultExport/SLA/Zipper.hpp
        src/Slic3r/Biz/ResultExport/ResultExportInteractor.cpp
        src/Slic3r/Biz/ResultExport/ResultExportDataFinalizer.cpp
        src/Slic3r/Biz/ResultExport/SLA/SL1.cpp
        src/Slic3r/Biz/ResultExport/SLA/Zipper.cpp

        include/Slic3r/Biz/PrintHost/IPrintHost.hpp
        include/Slic3r/Biz/PrintHost/PrintHostJob.hpp
        include/Slic3r/Biz/PrintHost/PrintHostJobManager.hpp
        include/Slic3r/Biz/PrintHost/PrintHostFactory.hpp
        include/Slic3r/Biz/PrintHost/PrintHostLocal.hpp
        include/Slic3r/Biz/PrintHost/PrintHostOctoPrint.hpp
        include/Slic3r/Biz/PrintHost/PrintHostPrusaLink.hpp
        include/Slic3r/Biz/PrintHost/PrintHostPrusaLinkStorage.hpp
        include/Slic3r/Biz/PrintHost/PrintHostPrusaConnect.hpp
        include/Slic3r/Biz/PrintHost/PrintHostPrusaConnectLocal.hpp
        include/Slic3r/Biz/PrintHost/PrintHostSL1Host.hpp
        include/Slic3r/Biz/PrintHost/PrintHostMoonraker.hpp
        include/Slic3r/Biz/PrintHost/PrintHostDuet.hpp
        include/Slic3r/Biz/PrintHost/PrintHostFlashAir.hpp
        include/Slic3r/Biz/PrintHost/PrintHostAstroBox.hpp
        include/Slic3r/Biz/PrintHost/PrintHostRepetier.hpp
        include/Slic3r/Biz/PrintHost/PrintHostMKS.hpp
        include/Slic3r/Biz/PrintHost/PrintHostJobInfoTag.hpp
        include/Slic3r/Biz/PrintHost/PrintHostJobData.hpp
        src/Slic3r/Biz/PrintHost/PrintHostJobManager.cpp
        src/Slic3r/Biz/PrintHost/PrintHostFactory.cpp
        src/Slic3r/Biz/PrintHost/PrintHostLocal.cpp
        src/Slic3r/Biz/PrintHost/PrintHostOctoPrint.cpp
        src/Slic3r/Biz/PrintHost/PrintHostPrusaLink.cpp
        src/Slic3r/Biz/PrintHost/PrintHostPrusaLinkStorage.cpp
        src/Slic3r/Biz/PrintHost/PrintHostPrusaConnect.cpp
        src/Slic3r/Biz/PrintHost/PrintHostPrusaConnectLocal.cpp
        src/Slic3r/Biz/PrintHost/PrintHostSL1Host.cpp
        src/Slic3r/Biz/PrintHost/PrintHostMoonraker.cpp
        src/Slic3r/Biz/PrintHost/PrintHostDuet.cpp
        src/Slic3r/Biz/PrintHost/PrintHostFlashAir.cpp
        src/Slic3r/Biz/PrintHost/PrintHostAstroBox.cpp
        src/Slic3r/Biz/PrintHost/PrintHostRepetier.cpp
        src/Slic3r/Biz/PrintHost/PrintHostMKS.cpp
        src/Slic3r/Biz/PrintHost/PrintHostJobData.cpp

        include/Slic3r/Biz/Emboss/IFontManager.hpp
        include/Slic3r/Biz/Emboss/Emboss.hpp
        include/Slic3r/Biz/Emboss/EmbossJob.hpp
        include/Slic3r/Biz/Emboss/NSVGUtils.hpp
        include/Slic3r/Biz/Emboss/TextPresetManager.hpp
        include/Slic3r/Biz/Emboss/TextLines.hpp
        include/Slic3r/Biz/Emboss/ShapeProvider.hpp
        include/Slic3r/Biz/Emboss/SurfaceDrag.hpp
        include/Slic3r/Biz/Emboss/SvgShapeProvider.hpp
        include/Slic3r/Biz/Emboss/TextShapeProvider.hpp
        include/Slic3r/Biz/Emboss/stbtt_FlattenCurves.hpp
        src/Slic3r/Biz/Emboss/Emboss.cpp
        src/Slic3r/Biz/Emboss/EmbossJob.cpp
        src/Slic3r/Biz/Emboss/NSVGUtils.cpp
        src/Slic3r/Biz/Emboss/TextPresetManager.cpp
        src/Slic3r/Biz/Emboss/TextLines.cpp
        src/Slic3r/Biz/Emboss/ShapeProvider.cpp
        src/Slic3r/Biz/Emboss/SurfaceDrag.cpp
        src/Slic3r/Biz/Emboss/SvgShapeProvider.cpp
        src/Slic3r/Biz/Emboss/TextShapeProvider.cpp
        src/Slic3r/Biz/Emboss/stbtt_FlattenCurves.cpp

        include/Slic3r/Biz/Network/IHttp.hpp
        include/Slic3r/Biz/Network/HttpFactory.hpp
        include/Slic3r/Biz/Network/HttpCurl.hpp
        include/Slic3r/Biz/ConnectLocal/ConnectLocalDiscovery.hpp
        src/Slic3r/Biz/ConnectLocal/ConnectLocalDiscovery.cpp
        include/Slic3r/Biz/Network/Bonjour.hpp
        include/Slic3r/Biz/Network/TCPConsole.hpp
        include/Slic3r/Biz/Network/ServiceConfig.hpp
        include/Slic3r/Biz/Network/ServerTrust.hpp
        include/Slic3r/Biz/Network/ServerTrustProbe.hpp
        include/Slic3r/Biz/Network/ServerTrustStore.hpp
        include/Slic3r/Biz/Network/Tls.hpp
        include/Slic3r/Biz/Network/Url.hpp
        include/Slic3r/Biz/Network/Jwt.hpp
        include/Slic3r/Biz/Network/MqttSubscriber.hpp
        src/Slic3r/Biz/Network/IHttp.cpp
        src/Slic3r/Biz/Network/HttpCurl.cpp
        src/Slic3r/Biz/Network/Bonjour.cpp
        src/Slic3r/Biz/Network/TCPConsole.cpp
        src/Slic3r/Biz/Network/ServiceConfig.cpp
        src/Slic3r/Biz/Network/ServerTrust.cpp
        src/Slic3r/Biz/Network/ServerTrustProbe.cpp
        src/Slic3r/Biz/Network/ServerTrustStore.cpp
        src/Slic3r/Biz/Network/Tls.cpp
        src/Slic3r/Biz/Network/Url.cpp
        src/Slic3r/Biz/Network/Jwt.cpp
        src/Slic3r/Biz/Network/HttpCurlFactory.cpp
        src/Slic3r/Biz/Network/MqttSubscriber.cpp

        include/Slic3r/Biz/SLAResultCache.hpp
        src/Slic3r/Biz/SLAResultCache.cpp
        include/Slic3r/Biz/SLAObjectCache.hpp
        src/Slic3r/Biz/SLAObjectCache.cpp
        include/Slic3r/Biz/SLAObjectRequest.hpp
        src/Slic3r/Biz/SLAObjectRequest.cpp

        include/Slic3r/Biz/UserAccount/IUserAccountListener.hpp
        include/Slic3r/Biz/UserAccount/IPairingCommunication.hpp
        include/Slic3r/Biz/UserAccount/IUserAccountSessionListener.hpp
        include/Slic3r/Biz/UserAccount/IUserAccountActionCallbacks.hpp
        include/Slic3r/Biz/UserAccount/UserAccountInteractor.hpp
        include/Slic3r/Biz/UserAccount/IUserAccountCommunication.hpp
        include/Slic3r/Biz/UserAccount/UserAccountCommunication.hpp
        include/Slic3r/Biz/UserAccount/UserAccountCommunicationDummy.hpp
        include/Slic3r/Biz/UserAccount/UserAccountCommunicationPairing.hpp
        include/Slic3r/Biz/UserAccount/UserAccountPairing.hpp
        include/Slic3r/Biz/UserAccount/UserAccountBackgroundWorker.hpp
        include/Slic3r/Biz/UserAccount/UserAccountSession.hpp
        include/Slic3r/Biz/UserAccount/UserAccountSessionDispatchBase.hpp
        include/Slic3r/Biz/UserAccount/UserAccountAction.hpp
        include/Slic3r/Biz/UserAccount/UserAccountActionStore.hpp
        include/Slic3r/Biz/UserAccount/UserAccountActionData.hpp
        include/Slic3r/Biz/UserAccount/UserAccountCommunicationBase.hpp
        include/Slic3r/Biz/UserAccount/UserAccountCommunicationTokenBase.hpp
        include/Slic3r/Biz/UserAccount/UserAccountTokenStore.hpp
        include/Slic3r/Biz/UserAccount/UserAccountTokenLog.hpp
        include/Slic3r/Biz/UserAccount/UserAccountCodeChallengeGenerator.hpp
        include/Slic3r/Biz/UserAccount/ConnectUtils.hpp
        src/Slic3r/Biz/UserAccount/UserAccountInteractor.cpp
        src/Slic3r/Biz/UserAccount/UserAccountCommunication.cpp
        src/Slic3r/Biz/UserAccount/UserAccountCommunicationPairing.cpp
        src/Slic3r/Biz/UserAccount/UserAccountPairing.cpp
        src/Slic3r/Biz/UserAccount/UserAccountSession.cpp
        src/Slic3r/Biz/UserAccount/UserAccountSessionDispatchBase.cpp
        src/Slic3r/Biz/UserAccount/UserAccountAction.cpp
        src/Slic3r/Biz/UserAccount/UserAccountCommunicationBase.cpp
        src/Slic3r/Biz/UserAccount/UserAccountCommunicationTokenBase.cpp
        src/Slic3r/Biz/UserAccount/UserAccountTokenStore.cpp
        src/Slic3r/Biz/UserAccount/UserAccountCodeChallengeGenerator.cpp
        src/Slic3r/Biz/UserAccount/ConnectUtils.cpp

        include/Slic3r/Biz/Connect/IConnectHandlerListener.hpp
        include/Slic3r/Biz/Connect/ConnectMessageHandler.hpp
        src/Slic3r/Biz/Connect/ConnectMessageHandler.cpp
        include/Slic3r/Biz/Connect/ConnectFileDownloadRequest.hpp
        src/Slic3r/Biz/Connect/ConnectFileDownloadRequest.cpp

        include/Slic3r/Biz/ConnectPrinter/ConnectPrinter.hpp
        src/Slic3r/Biz/ConnectPrinter/ConnectPrinter.cpp
        include/Slic3r/Biz/ConnectPrinter/ConnectPrinterService.hpp
        src/Slic3r/Biz/ConnectPrinter/ConnectPrinterService.cpp
        include/Slic3r/Biz/ConnectPrinter/ConnectPrinterUpdates.hpp
        src/Slic3r/Biz/ConnectPrinter/ConnectPrinterUpdates.cpp
        include/Slic3r/Biz/ConnectPrinter/ConnectFavoriteMaterials.hpp
        src/Slic3r/Biz/ConnectPrinter/ConnectFavoriteMaterials.cpp
        include/Slic3r/Biz/ConnectPrinter/ConnectFavoriteMaterialService.hpp
        src/Slic3r/Biz/ConnectPrinter/ConnectFavoriteMaterialService.cpp

        include/Slic3r/Biz/AppVersion/AppVersionCheck.hpp
        src/Slic3r/Biz/AppVersion/AppVersionCheck.cpp

        include/Slic3r/Biz/SHA256.hpp

        include/Slic3r/Biz/AppInstance/AbstractAppInstanceMessageHandler.hpp
        include/Slic3r/Biz/AppInstance/AppInstanceMessageHandlerFactory.hpp
        include/Slic3r/Biz/AppInstance/AppInstanceUtils.hpp
        src/Slic3r/Biz/AppInstance/AbstractAppInstanceMessageHandler.cpp
        src/Slic3r/Biz/AppInstance/AppInstanceUtils.cpp
        include/Slic3r/Biz/Config/ConfigSerialize.hpp
        include/Slic3r/Biz/Config/ConfigLegacy.hpp
        src/Slic3r/Biz/Config/ConfigSerialize.cpp
        src/Slic3r/Biz/Config/Legacy/Config.hpp
        src/Slic3r/Biz/Config/Legacy/Config.cpp
        src/Slic3r/Biz/Config/Legacy/PrintConfig.hpp
        src/Slic3r/Biz/Config/Legacy/PrintConfig.cpp
        src/Slic3r/Biz/Config/Legacy/Point.hpp
        src/Slic3r/Biz/Config/Legacy/Point.cpp
        src/Slic3r/Biz/Config/Legacy/clonable_ptr.hpp
        src/Slic3r/Biz/Config/Legacy/Thumbnails.hpp
        src/Slic3r/Biz/Config/Legacy/Thumbnails.cpp
        src/Slic3r/Biz/Config/ConfigLegacy.cpp
        src/Slic3r/Biz/Config/Legacy/3mf_legacy.cpp
        include/Slic3r/Biz/Config/3mf_legacy.hpp

        include/Slic3r/Biz/Config/ConfigLoad.hpp
        src/Slic3r/Biz/Config/ConfigLoad.cpp
        src/Slic3r/Biz/Config/ConfigJson.hpp
        src/Slic3r/Biz/Config/ConfigJson.cpp

        include/Slic3r/Biz/Config/BedShape.hpp
        src/Slic3r/Biz/Config/BedShape.cpp

        src/Slic3r/Biz/JsonValueJson.cpp
        src/Slic3r/Biz/JsonValueJson.hpp

        src/Slic3r/Biz/ProjectMetadataJson.hpp
        src/Slic3r/Biz/ProjectMetadataJson.cpp
        src/Slic3r/Biz/Config/HwConfigJson.hpp
        src/Slic3r/Biz/Config/HwConfigJson.cpp
        include/Slic3r/Biz/Config/SelectedPresetJson.hpp
        src/Slic3r/Biz/Config/SelectedPresetJson.cpp
        src/Slic3r/Biz/Config/GCodeMetadataJson.hpp
        src/Slic3r/Biz/Config/GCodeMetadataJson.cpp
        src/Slic3r/Biz/Config/FeatureStructurizer.cpp
        src/Slic3r/Biz/Config/FeatureStructurizer.hpp
        include/Slic3r/Biz/Format/3mf.hpp
        include/Slic3r/Biz/Format/Metadata.hpp
        include/Slic3r/Biz/Format/ProjectFileConstants.hpp
        include/Slic3r/Biz/Format/ResultLoad3mf.hpp
        include/Slic3r/Biz/Format/Store3mfException.hpp
        src/Slic3r/Biz/Format/3mf.cpp
        #src / Slic3r / Biz / Format / 3mf / BuildTicket.cpp
        #src / Slic3r / Biz / Format / 3mf / BuildTicket.hpp
        src/Slic3r/Biz/Format/3mf/Metadata.cpp
        src/Slic3r/Biz/Format/3mf/Model3mf.cpp
        src/Slic3r/Biz/Format/3mf/Model3mf.hpp
        src/Slic3r/Biz/Format/3mf/ModelMap.hpp
        src/Slic3r/Biz/Format/3mf/PrusaFile.cpp
        src/Slic3r/Biz/Format/3mf/PrusaFile.hpp
        src/Slic3r/Biz/Format/3mf/Relations.cpp
        src/Slic3r/Biz/Format/3mf/Relations.hpp
        src/Slic3r/Biz/Format/3mf/ResultLoad3mf.cpp
        include/Slic3r/Biz/Format/VirtualExtruder.hpp
        src/Slic3r/Biz/Format/VirtualExtruder.cpp

        include/Slic3r/Biz/FileLoadingLogic.hpp
        src/Slic3r/Biz/FileLoadingLogic.cpp
        include/Slic3r/Biz/FileOpen/ArchiveEntry.hpp
        include/Slic3r/Biz/FileOpen/FileLoadJob.hpp
        include/Slic3r/Biz/FileOpen/FileOpeningInteractor.hpp
        src/Slic3r/Biz/FileOpen/FileOpeningInteractor.cpp
        include/Slic3r/Biz/MeshExportLogic.hpp
        src/Slic3r/Biz/MeshExportLogic.cpp
        include/Slic3r/Biz/VolumeReloadLogic.hpp
        src/Slic3r/Biz/VolumeReloadLogic.cpp
        include/Slic3r/Biz/Format/STL.hpp
        src/Slic3r/Biz/Format/STL.cpp
        include/Slic3r/Biz/Format/SVG.hpp
        src/Slic3r/Biz/Format/SVG.cpp
        src/Slic3r/Biz/Format/OBJ.cpp
        include/Slic3r/Biz/Format/OBJ.hpp
        src/Slic3r/Biz/Format/objparser.cpp
        src/Slic3r/Biz/Format/objparser.hpp
        include/Slic3r/Biz/Format/STEP.hpp
        src/Slic3r/Biz/Format/STEP.cpp

        include/Slic3r/Biz/ArrangeInteractor.hpp
        src/Slic3r/Biz/ArrangeInteractor.cpp
        include/Slic3r/Biz/ClipboardInteractor.hpp
        src/Slic3r/Biz/ClipboardInteractor.cpp
        include/Slic3r/Biz/ExtruderInteractor.hpp
        src/Slic3r/Biz/ExtruderInteractor.cpp
        include/Slic3r/Biz/ExtruderUsage.hpp

        include/Slic3r/Biz/IMdb.hpp
        include/Slic3r/Biz/IColorsChangedListener.hpp
        include/Slic3r/Biz/ProjectSettingsInteractor.hpp
        include/Slic3r/Biz/IVirtualExtrudersChangedListener.hpp
        include/Slic3r/Biz/VirtualExtrudersConfig.hpp
        src/Slic3r/Biz/ProjectSettingsInteractor.cpp

        include/Slic3r/Biz/PresetUpdater/IPresetUpdaterResultListener.hpp
        include/Slic3r/Biz/PresetUpdater/PresetUpdaterInteractor.hpp
        include/Slic3r/Biz/PresetUpdater/PresetUpdaterJob.hpp
        include/Slic3r/Biz/PresetUpdater/PresetUpdaterProgress.hpp
        include/Slic3r/Biz/PresetUpdater/PresetUpdaterReconfigurationList.hpp
        include/Slic3r/Biz/PresetUpdater/PresetUpdaterRepositoryDescriptor.hpp
        include/Slic3r/Biz/PresetUpdater/PresetUpdaterReason.hpp
        include/Slic3r/Biz/PresetUpdater/PresetUpdaterStaging.hpp
        src/Slic3r/Biz/PresetUpdater/PresetUpdaterStaging.cpp
        include/Slic3r/Biz/PresetUpdater/PresetUpdaterWarning.hpp
        src/Slic3r/Biz/PresetUpdater/PresetUpdaterProcessStatus.hpp
        src/Slic3r/Biz/PresetUpdater/PresetUpdaterProcessStatus.cpp
        src/Slic3r/Biz/PresetUpdater/PresetUpdaterRepository.hpp
        src/Slic3r/Biz/PresetUpdater/PresetUpdaterRepository.cpp
        src/Slic3r/Biz/PresetUpdater/PresetUpdaterRepositorySync.hpp
        src/Slic3r/Biz/PresetUpdater/PresetUpdaterRepositorySync.cpp
        src/Slic3r/Biz/PresetUpdater/PresetUpdaterRepositoryDatabase.hpp
        src/Slic3r/Biz/PresetUpdater/PresetUpdaterRepositoryDatabase.cpp
        src/Slic3r/Biz/PresetUpdater/PresetUpdaterIndex.hpp
        src/Slic3r/Biz/PresetUpdater/PresetUpdaterIndex.cpp
        src/Slic3r/Biz/PresetUpdater/PresetUpdaterInteractor.cpp
        src/Slic3r/Biz/PresetUpdater/PresetUpdaterReconfigurationList.cpp
        src/Slic3r/Biz/PresetUpdater/PresetUpdaterUtils.hpp
        src/Slic3r/Biz/PresetUpdater/PresetUpdaterUtils.cpp
        src/Slic3r/Biz/PresetUpdater/PresetUpdaterFileHash.hpp
        src/Slic3r/Biz/PresetUpdater/PresetUpdaterFileHash.cpp
        src/Slic3r/Biz/PresetUpdater/PresetUpdaterRepositoryDescriptor.cpp

        include/Slic3r/App/AppConfig.hpp
        src/Slic3r/App/AppConfig.cpp
        include/Slic3r/App/ConnectLocalTrust.hpp
        src/Slic3r/App/ConnectLocalTrust.cpp
        include/Slic3r/App/ConnectServiceName.hpp
        src/Slic3r/App/ConnectServiceName.cpp
        include/Slic3r/App/AccountServiceSwitcher.hpp
        src/Slic3r/App/AccountServiceSwitcher.cpp
        include/Slic3r/App/AppConfigInteractor.hpp
        src/Slic3r/App/AppConfigInteractor.cpp
        include/Slic3r/App/IAppConfigChangedListener.hpp
        include/Slic3r/App/PresetUpdater/PresetUpdaterCLI.hpp
        src/Slic3r/App/PresetUpdater/PresetUpdaterCLI.cpp
        include/Slic3r/App/AppSettingsAdvanced.hpp
        src/Slic3r/App/AppSettingsAdvanced.cpp

        include/Slic3r/Biz/RemovableDrive/RemovableDriveService.hpp
        include/Slic3r/Biz/RemovableDrive/IRemovableDriveMonitor.hpp
        include/Slic3r/Biz/RemovableDrive/RemovableDriveData.hpp
        include/Slic3r/Biz/RemovableDrive/IRemovableDriveStatusListener.hpp

        include/Slic3r/App/DisplayStrings.hpp
        src/Slic3r/App/DisplayStrings.cpp

        include/Slic3r/App/PrusaLinkStorageListener.hpp
        src/Slic3r/App/PrusaLinkStorageListener.cpp

        include/Slic3r/Biz/FileDownloader/FileDownloaderInteractor.hpp
        src/Slic3r/Biz/FileDownloader/FileDownloaderInteractor.cpp
        include/Slic3r/Biz/FileDownloader/FileDownloaderJob.hpp
        src/Slic3r/Biz/FileDownloader/FileDownloaderJob.cpp
        include/Slic3r/Biz/FileDownloader/IFileDownloaderListener.hpp
        include/Slic3r/Biz/FileDownloader/FileDownloaderJobData.hpp
        include/Slic3r/App/AppConfigProvider.hpp
        src/Slic3r/App/AppConfigProvider.cpp

        include/Slic3r/App/PrinterSearchFunction.hpp
        src/Slic3r/App/PrinterSearchFunction.cpp

        include/Slic3r/App/AddPrinterPanel.hpp
        src/Slic3r/App/AddPrinterPanel.cpp

        src/Slic3r/Biz/Utils/MeshRaycaster.cpp
        include/Slic3r/Biz/Utils/MeshRaycaster.hpp

        include/Slic3r/Biz/PhysicalPrinter/PhysicalPrinterInteractor.hpp
        src/Slic3r/Biz/PhysicalPrinter/PhysicalPrinterInteractor.cpp
        include/Slic3r/Biz/PhysicalPrinter/PhysicalPrinterConfig.hpp
        src/Slic3r/Biz/PhysicalPrinter/PhysicalPrinterConfig.cpp
        include/Slic3r/Biz/PhysicalPrinter/PhysicalPrinterJson.hpp
        src/Slic3r/Biz/PhysicalPrinter/PhysicalPrinterJson.cpp
        include/Slic3r/Biz/PhysicalPrinter/PhysicalPrinterStorage.hpp
        src/Slic3r/Biz/PhysicalPrinter/PhysicalPrinterStorage.cpp
        include/Slic3r/Biz/PhysicalPrinter/IPhysicalPrinterChangedListener.hpp

        include/Slic3r/Biz/ExportDestination/ExportDestination.hpp
        src/Slic3r/Biz/ExportDestination/ExportDestination.cpp
        include/Slic3r/Biz/ExportDestination/ExportDestinationInteractor.hpp
        src/Slic3r/Biz/ExportDestination/ExportDestinationInteractor.cpp
        include/Slic3r/Biz/ExportDestination/IExportDestinationChangedListener.hpp
        include/Slic3r/App/ExportDestinationButton.hpp
        src/Slic3r/App/ExportDestinationButton.cpp

        include/Slic3r/App/Undo/Store.hpp
        src/Slic3r/App/Undo/Store.cpp
        include/Slic3r/App/Undo/BedSelectionState.hpp
        src/Slic3r/App/Undo/BedSelectionState.cpp
        include/Slic3r/App/Undo/Stack.hpp
        src/Slic3r/App/Undo/Stack.cpp
        include/Slic3r/App/Undo/ToolState.hpp

        src/Slic3r/App/Undo/ModelSerialize.hpp
        src/Slic3r/App/Undo/ModelSerialize.cpp
        src/Slic3r/App/Undo/ObjectSelectionSerialize.hpp
        src/Slic3r/App/Undo/ObjectSelectionSerialize.cpp
        src/Slic3r/App/Undo/ConfigContainerListSerialize.hpp
        src/Slic3r/App/Undo/ConfigContainerListSerialize.cpp
        src/Slic3r/App/Undo/BedSelectionStateSerialize.hpp
        src/Slic3r/App/Undo/BedSelectionStateSerialize.cpp
        src/Slic3r/App/Undo/ToolStateSerialize.hpp
        src/Slic3r/App/Undo/ToolStateSerialize.cpp

        include/Slic3r/App/Lua/ProjectApi.hpp
        src/Slic3r/App/Lua/ProjectApi.cpp
        include/Slic3r/App/Lua/Plugin.hpp
        src/Slic3r/App/Lua/Plugin.cpp
        include/Slic3r/App/Lua/PluginVisibility.hpp
        src/Slic3r/App/Lua/PluginVisibility.cpp
        include/Slic3r/App/Lua/PluginRegistry.hpp
        src/Slic3r/App/Lua/PluginRegistry.cpp
        include/Slic3r/App/Lua/PluginSystem.hpp
        src/Slic3r/App/Lua/PluginSystem.cpp
        include/Slic3r/App/Lua/PrintModePlugins.hpp
        src/Slic3r/App/Lua/PrintModePlugins.cpp
        include/Slic3r/App/Lua/PluginDialog.hpp
        src/Slic3r/App/Lua/PluginDialog.cpp
        include/Slic3r/App/Lua/IPluginRescanListener.hpp
        include/Slic3r/App/Lua/PluginBundle.hpp
        src/Slic3r/App/Lua/PluginBundle.cpp
        include/Slic3r/App/Lua/PluginCliOps.hpp
        src/Slic3r/App/Lua/PluginCliOps.cpp
        src/Slic3r/App/Lua/PluginCliOpsLicenses.hpp
        src/Slic3r/App/Lua/PluginCliOpsLicenses.cpp
        include/Slic3r/App/Lua/PublicKeyRegistry.hpp
        src/Slic3r/App/Lua/PublicKeyRegistry.cpp
        include/Slic3r/App/Lua/IPluginInstallationListener.hpp
        include/Slic3r/App/Lua/MarketplaceClient.hpp
        src/Slic3r/App/Lua/MarketplaceClient.cpp
        include/Slic3r/App/Mcp/IModifyingToolPolicy.hpp
        include/Slic3r/App/Mcp/ModifyingToolPolicy.hpp
        src/Slic3r/App/Mcp/ModifyingToolPolicy.cpp
        include/Slic3r/App/Mcp/MainThreadToolExecutor.hpp
        src/Slic3r/App/Mcp/MainThreadToolExecutor.cpp
        include/Slic3r/App/Mcp/McpServerController.hpp
        src/Slic3r/App/Mcp/McpServerController.cpp
        include/Slic3r/App/Mcp/McpServerStatus.hpp
        src/Slic3r/App/Mcp/McpServerStatus.cpp
        include/Slic3r/App/Mcp/McpServerStatusText.hpp
        src/Slic3r/App/Mcp/McpServerStatusText.cpp
        include/Slic3r/App/Mcp/McpClientConfiguration.hpp
        src/Slic3r/App/Mcp/McpClientConfiguration.cpp
        include/Slic3r/App/Mcp/McpServerStatusNotification.hpp
        src/Slic3r/App/Mcp/McpServerStatusNotification.cpp
        include/Slic3r/App/Mcp/McpServerFooter.hpp
        src/Slic3r/App/Mcp/McpServerFooter.cpp
        include/Slic3r/App/Mcp/McpServerKeyStore.hpp
        src/Slic3r/App/Mcp/McpServerKeyStore.cpp
        include/Slic3r/App/Mcp/StateToolGroup.hpp
        src/Slic3r/App/Mcp/StateToolGroup.cpp
        include/Slic3r/App/Mcp/SceneToolGroup.hpp
        src/Slic3r/App/Mcp/SceneToolGroup.cpp
        src/Slic3r/App/Mcp/ToolJsonUtils.hpp
        src/Slic3r/App/Mcp/ToolJsonUtils.cpp
        include/Slic3r/App/Mcp/SlicingToolGroup.hpp
        src/Slic3r/App/Mcp/SlicingToolGroup.cpp
        include/Slic3r/App/Mcp/ExportToolGroup.hpp
        src/Slic3r/App/Mcp/ExportToolGroup.cpp
        include/Slic3r/App/Mcp/ProjectToolGroup.hpp
        src/Slic3r/App/Mcp/ProjectToolGroup.cpp
        include/Slic3r/App/Mcp/PresetToolGroup.hpp
        src/Slic3r/App/Mcp/PresetToolGroup.cpp
        src/Slic3r/App/Mcp/PrinterUtils.hpp
        src/Slic3r/App/Mcp/RecordingDialogProvider.hpp
        src/Slic3r/App/Mcp/RecordingDialogProvider.cpp
        include/Slic3r/App/Mcp/ConfigToolGroup.hpp
        src/Slic3r/App/Mcp/ConfigToolGroup.cpp
        include/Slic3r/App/Mcp/ObjectConfigToolGroup.hpp
        src/Slic3r/App/Mcp/ObjectConfigToolGroup.cpp
        include/Slic3r/App/Mcp/PaintingToolGroup.hpp
        src/Slic3r/App/Mcp/PaintingToolGroup.cpp
        include/Slic3r/App/Mcp/HeightRangeToolGroup.hpp
        src/Slic3r/App/Mcp/HeightRangeToolGroup.cpp
        include/Slic3r/App/Mcp/GCodePreviewToolGroup.hpp
        src/Slic3r/App/Mcp/GCodePreviewToolGroup.cpp
        include/Slic3r/App/Mcp/ViewToolGroup.hpp
        src/Slic3r/App/Mcp/ViewToolGroup.cpp
        include/Slic3r/App/Mcp/WindowFrame.hpp
        src/Slic3r/App/Mcp/WindowFrame.cpp
        include/Slic3r/App/Mcp/GCodeViewToolGroup.hpp
        src/Slic3r/App/Mcp/GCodeViewToolGroup.cpp
        src/Slic3r/App/Mcp/BedLookup.hpp
        src/Slic3r/App/Mcp/BedLookup.cpp

        src/Slic3r/App/Console/ConsoleInput.hpp
        src/Slic3r/App/Console/ConsoleInput.cpp

        include/Slic3r/App/CustomGCodeMigration.hpp
        src/Slic3r/App/CustomGCodeMigration.cpp

        include/Slic3r/Biz/HwConfigMatchers.hpp
        src/Slic3r/Biz/HwConfigMatchers.cpp
        include/Slic3r/App/Plater/GizmoTimeouts.hpp
        include/Slic3r/App/ObjectListItem.hpp
        src/Slic3r/App/ObjectListItem.cpp
        include/Slic3r/App/ObjectList/PrinterGroupItem.hpp
        src/Slic3r/App/ObjectList/PrinterGroupItem.cpp
        include/Slic3r/App/ObjectList/ConfigContainerBedItem.hpp
        src/Slic3r/App/ObjectList/ConfigContainerBedItem.cpp
        include/Slic3r/App/ObjectList/TreeNodeButton.hpp
        src/Slic3r/App/ObjectList/TreeNodeButton.cpp
        include/Slic3r/App/ObjectList/ExtruderMarkerReactor.hpp
        src/Slic3r/App/ObjectList/ExtruderMarkerReactor.cpp
        include/Slic3r/App/ObjectList/ObjectItem.hpp
        src/Slic3r/App/ObjectList/ObjectItem.cpp
        include/Slic3r/App/ObjectList/VolumeItem.hpp
        src/Slic3r/App/ObjectList/VolumeItem.cpp
        include/Slic3r/App/ObjectList/InstanceItem.hpp
        src/Slic3r/App/ObjectList/InstanceItem.cpp
        include/Slic3r/App/ObjectList/BedSlicedInfo.hpp
        src/Slic3r/App/ObjectList/BedSlicedInfo.cpp

        include/Slic3r/Biz/MatDb/MatDbClient.hpp
        src/Slic3r/Biz/MatDb/MatDbClient.cpp
        include/Slic3r/Biz/MatDb/MatDbInteractor.hpp
        src/Slic3r/Biz/MatDb/MatDbInteractor.cpp
        src/Slic3r/Biz/Preset/PresetMatchRuleFactor.hpp
        src/Slic3r/Biz/Preset/PresetMatchRuleFactor.cpp
        include/Slic3r/App/Config/ToolToFeatureDialog.hpp
        src/Slic3r/App/Config/ToolToFeatureDialog.cpp
        include/Slic3r/App/Config/ToolToFeatureDialogHeader.hpp
        src/Slic3r/App/Config/ToolToFeatureDialogHeader.cpp
        include/Slic3r/App/Config/ToolToFeatureExtruderButton.hpp
        src/Slic3r/App/Config/ToolToFeatureExtruderButton.cpp
        include/Slic3r/App/Config/ExtruderIdButtonGroup.hpp
        src/Slic3r/App/Config/ExtruderIdButtonGroup.cpp
)

if (WIN32)
    list(APPEND SLIC3R_SHARED_FILES
            src/Slic3r/Biz/SHA256Win32.cpp
            src/Slic3r/Biz/AppInstance/AppInstanceMessageHandlerWin32.hpp
            src/Slic3r/Biz/AppInstance/AppInstanceMessageHandlerWin32.cpp
            src/Slic3r/Biz/AppInstance/AppInstanceMessageHandlerFactoryWin32.cpp
            src/Slic3r/Biz/RemovableDrive/RemovableDriveServiceWin32.cpp
            src/Slic3r/Biz/RemovableDrive/RemovableDriveMonitorWin32.hpp
            src/Slic3r/Biz/RemovableDrive/RemovableDriveMonitorWin32.cpp
    )
elseif (APPLE)
    list(APPEND SLIC3R_SHARED_FILES
            src/Slic3r/Biz/SHA256Mac.cpp
            src/Slic3r/Biz/AppInstance/AppInstanceMessageHandlerMac.hpp
            include/Slic3r/Biz/AppInstance/AppInstanceMessageHandlerMacWrapper.h
            src/Slic3r/Biz/AppInstance/AppInstanceMessageHandlerMac.mm
            src/Slic3r/Biz/AppInstance/AppInstanceMessageHandlerFactoryMac.cpp
            include/Slic3r/Biz/AppInstance/SingleInstanceCheckerLock.hpp
            src/Slic3r/Biz/AppInstance/SingleInstanceCheckerLock.cpp
            src/Slic3r/Biz/RemovableDrive/RemovableDriveServiceMac.cpp
            src/Slic3r/Biz/RemovableDrive/RemovableDriveMonitorMac.hpp
            src/Slic3r/Biz/RemovableDrive/RemovableDriveMonitorMac.cpp
            src/Slic3r/Biz/RemovableDrive/RemovableDriveMonitorInnerMac.h
            src/Slic3r/Biz/RemovableDrive/RemovableDriveMonitorInnerMac.mm
    )
elseif (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    list(APPEND SLIC3R_SHARED_FILES
            src/Slic3r/Biz/SHA256Linux.cpp
            src/Slic3r/Biz/AppInstance/AppInstanceMessageHandlerLinux.hpp
            src/Slic3r/Biz/AppInstance/AppInstanceMessageHandlerLinux.cpp
            src/Slic3r/Biz/AppInstance/AppInstanceMessageHandlerFactoryLinux.cpp
            include/Slic3r/Biz/AppInstance/SingleInstanceCheckerLock.hpp
            src/Slic3r/Biz/AppInstance/SingleInstanceCheckerLock.cpp
            src/Slic3r/Biz/RemovableDrive/RemovableDriveServiceLinux.cpp
            src/Slic3r/Biz/RemovableDrive/RemovableDriveMonitorLinux.hpp
            src/Slic3r/Biz/RemovableDrive/RemovableDriveMonitorLinux.cpp
    )
endif ()


if(SLIC3R_BUILD_TESTS)
    list(APPEND SLIC3R_SHARED_FILES
            test/Slic3r/Biz/Network/MockHttp.hpp
            test/Slic3r/Biz/Network/MockHttpFactory.cpp
            test/Slic3r/Biz/Network/MockHttpFactory.hpp
    )
endif()

# Silence this one warning in the one legacy file.
if (NOT MSVC)
    set_source_files_properties(
            "src/Slic3r/Biz/Config/Legacy/3mf_legacy.cpp"
            "src/Slic3r/Biz/Config/Legacy/Config.cpp"
            "src/Slic3r/Biz/Config/Legacy/PrintConfig.cpp"
            "src/Slic3r/Biz/Config/Legacy/Thumbnails.cpp"
            PROPERTIES COMPILE_FLAGS "-Wno-overloaded-virtual"
    )
endif()


find_package(NanoSVG REQUIRED)
find_package(nlohmann_json 3.11 REQUIRED)
find_package(EXPAT CONFIG REQUIRED)
find_package(pugixml CONFIG REQUIRED)
find_package(PahoMqttCpp REQUIRED)
# libcrypto parses and verifies the X.509 certificates of the Connect Local server for the web
# views (Biz/Network/Tls.cpp). The deps build OpenSSL on every platform (Paho MQTT needs it too).
find_package(OpenSSL REQUIRED)

if (APPLE)
    set(USE_NATIVE_MENU_DEFINE "-DUSE_NATIVE_MENU")
endif()

if ("${SLIC3R_YAML}" STREQUAL "libfyaml")
    find_package(fyaml REQUIRED)
    set(YAML_LIB fyaml::fyaml)
    set(SLIC3R_SHARED_FILES
            ${SLIC3R_SHARED_FILES}
            src/Slic3r/Yaml/YamlAdapterLibfyaml.hpp
            src/Slic3r/Yaml/YamlAdapterLibfyaml.cpp
    )
    set(SLIC3R_YAML_DEFINE "-DSLIC3R_YAML_LIBFYAML")
elseif ("${SLIC3R_YAML}" STREQUAL "yaml-cpp")
    find_package(yaml-cpp REQUIRED)
    set(YAML_LIB yaml-cpp::yaml-cpp)
    set(SLIC3R_SHARED_FILES
            ${SLIC3R_SHARED_FILES}
            src/Slic3r/Biz/Yaml/YamlAdapterYamlCpp.hpp
            src/Slic3r/Biz/Yaml/YamlAdapterYamlCpp.cpp
    )
    set(SLIC3R_YAML_DEFINE "-DSLIC3R_YAML_YAMLCPP")
elseif ("${SLIC3R_YAML}" STREQUAL "ryml")
    # RapidYAML
    find_package(ryml CONFIG REQUIRED)  # provides target ryml::ryml

    if (TARGET ryml::ryml)
        set(YAML_LIB ryml::ryml)
    elseif (TARGET ryml) # rare fallback
        set(YAML_LIB ryml)
    else ()
        message(FATAL_ERROR "Found ryml but no CMake target (expected ryml::ryml).")
    endif ()

    set(SLIC3R_SHARED_FILES
            ${SLIC3R_SHARED_FILES}
            src/Slic3r/Biz/Yaml/YamlAdapterRyml.hpp
            src/Slic3r/Biz/Yaml/YamlAdapterRyml.cpp
    )
    set(SLIC3R_YAML_DEFINE "-DSLIC3R_YAML_RYML")
else ()
    message(FATAL_ERROR "No YAML library selected, allowed values are \"libfyaml\", \"yaml-cpp\", passed \"${SLIC}\"")
endif ()


find_package(magic_enum REQUIRED)
find_package(libdeflate CONFIG REQUIRED)

slic3r_remap_configs("pugixml::static;PahoMqttCpp::paho-mqttpp3-static;${YAML_LIB}" RelWithDebInfo Release)

# AUTHORS.md from the root of the repository is compiled into the About dialog
set(SLIC3R_AUTHORS_FILE ${CMAKE_SOURCE_DIR}/AUTHORS.md)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${SLIC3R_AUTHORS_FILE})
file(READ ${SLIC3R_AUTHORS_FILE} SLIC3R_AUTHORS_MARKDOWN)
configure_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/src/Slic3r/App/AuthorsMarkdown.hpp.in
    ${CMAKE_CURRENT_BINARY_DIR}/include/Slic3r/App/AuthorsMarkdown.hpp
    @ONLY
)

add_library(slic3r-shared STATIC ${SLIC3R_SHARED_FILES})

# MSVC's LTCG inflates object files to the point where the COFF static library
# format's 4 GB size limit is exceeded. Disable LTO for this target until
# slic3r-shared is split into smaller libraries.
if (MSVC)
    set_target_properties(slic3r-shared PROPERTIES INTERPROCEDURAL_OPTIMIZATION_RELEASE FALSE)
endif()

target_link_libraries(slic3r-shared PUBLIC
        slic3r-platform
        slic3r-render
        slic3r-biz-lua
        slic3r-biz-crypto
        slic3r-biz-mcp
        libvgcode
        libslic3r
        libpgcode
        fmt::fmt
        slic3r-app-yoga
        slic3r-biz-algorithms
        slic3r-biz-i18n
        slic3r-biz-arrange
        nlohmann_json::nlohmann_json
        ${YAML_LIB}
        magic_enum::magic_enum
        fastfloat
        expat::expat
        TBB::tbb
        TBB::tbbmalloc
        pugixml::pugixml
        libcereal
        libdeflate::libdeflate_static
        PahoMqttCpp::paho-mqttpp3-static
        OpenSSL::Crypto
)
target_compile_definitions(slic3r-shared PUBLIC ${SLIC3R_YAML_DEFINE} ${USE_NATIVE_MENU_DEFINE})
if (SLIC3R_SENTRY_DSN)
    target_compile_definitions(slic3r-shared PUBLIC
            SLIC3R_SENTRY
            "SLIC3R_SENTRY_DSN=\"${SLIC3R_SENTRY_DSN}\""
    )
endif()

if (EMSCRIPTEN)
    #target_link_libraries(slic3r - shared PUBLIC png - mt)
else()
    find_package(CURL REQUIRED)

    add_library(libcurl INTERFACE)
    target_link_libraries(libcurl INTERFACE CURL::libcurl)

    #Fixing curl's cmake config script bugs
    if (NOT WIN32)
        #Required by libcurl
        find_package(ZLIB REQUIRED)
        target_link_libraries(libcurl INTERFACE ZLIB::ZLIB)
    else()
        target_link_libraries(libcurl INTERFACE crypt32)
    endif()

    target_link_libraries(slic3r-shared PUBLIC PNG::PNG libvgcode libcurl)
endif ()
if (WIN32)
    target_link_libraries(slic3r-shared PUBLIC shlwapi)
endif ()
if (APPLE)
    FIND_LIBRARY(DISKARBITRATION_LIBRARY DiskArbitration)
    target_link_libraries(slic3r-shared PUBLIC ${DISKARBITRATION_LIBRARY})
endif()

target_include_directories(slic3r-shared PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src ${CMAKE_CURRENT_BINARY_DIR}/include)

if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(DBus1 REQUIRED)
    target_link_libraries(slic3r-shared PUBLIC dbus-1)
endif()

if (NOT WIN32)
    if (SLIC3R_FHS)
        #CMAKE_INSTALL_FULL_DATAROOTDIR : read - only architecture - independent data root(share)
        set(SLIC3R_FHS_RESOURCES "${CMAKE_INSTALL_FULL_DATAROOTDIR}/PrusaSlicer")
        install(DIRECTORY ${SLIC3R_RESOURCES_DIR}/ DESTINATION ${SLIC3R_FHS_RESOURCES})
        target_compile_definitions(slic3r-shared PUBLIC SLIC3R_FHS SLIC3R_FHS_RESOURCES="${SLIC3R_FHS_RESOURCES}")
    else ()
        install(DIRECTORY "${SLIC3R_RESOURCES_DIR}/" DESTINATION "${CMAKE_INSTALL_PREFIX}/resources")
    endif ()
endif()

if (SLIC3R_REPO_URL)
    target_compile_definitions(slic3r-shared PRIVATE SLIC3R_REPO_URL="${SLIC3R_REPO_URL}")
endif()

if (SLIC3R_ALLOW_LOCALHOST_SERVICES)
    target_compile_definitions(slic3r-shared PRIVATE SLIC3R_ALLOW_LOCALHOST_SERVICES)
endif()

if (SLIC3R_ENABLE_WEBKIT)
    target_compile_definitions(slic3r-shared PRIVATE SLIC3R_HAS_WEBKIT)
endif()

if (SLIC3R_ENABLE_WIN10_MESH_REPAIR)
    target_compile_definitions(slic3r-shared PRIVATE SLIC3R_ENABLE_WIN10_MESH_REPAIR=$<BOOL:${SLIC3R_ENABLE_WIN10_MESH_REPAIR}>)
endif()

if (SLIC3R_ENABLE_FORMAT_STEP)
    target_compile_definitions(slic3r-shared PRIVATE SLIC3R_ENABLE_FORMAT_STEP=$<BOOL:${SLIC3R_ENABLE_FORMAT_STEP}>)
    get_target_property(OCCT_TYPE OCCTWrapper TYPE)
    if (OCCT_TYPE STREQUAL "MODULE_LIBRARY")
        add_dependencies(slic3r-shared OCCTWrapper)
        #We cannot link against a MODULE library, so we add the include directory manually.
        target_include_directories(slic3r-shared PRIVATE ${CMAKE_SOURCE_DIR}/src/occt_wrapper)
    else ()
        target_link_libraries(slic3r-shared PRIVATE OCCTWrapper)
    endif ()
endif()

if (SLIC3R_DEBUG_PRESET_CACHE)
    target_compile_definitions(slic3r-shared PRIVATE SLIC3R_DEBUG_PRESET_CACHE=$<BOOL:${SLIC3R_DEBUG_PRESET_CACHE}>)
endif()

add_target_to_doxygen(slic3r-shared)
add_target_to_lua_docs(slic3r-shared)
slic3r_add_tracy(slic3r-shared)

if (SLIC3R_PCH)
    target_precompile_headers(slic3r-shared REUSE_FROM slic3r-domain)
    if (APPLE)
        # These .mm (Objective-C++) sources can't reuse a PCH that was compiled
        # as plain C++ (slic3r-domain has no Objective-C sources), since the
        # compiler enables Objective-C for .mm files but the PCH was built
        # without it, causing "Objective-C was disabled in PCH file but is
        # currently enabled". Just compile the header from scratch for them.
        set_source_files_properties(
                src/Slic3r/Biz/AppInstance/AppInstanceMessageHandlerMac.mm
                src/Slic3r/Biz/RemovableDrive/RemovableDriveMonitorInnerMac.mm
                PROPERTIES SKIP_PRECOMPILE_HEADERS ON
        )
    endif()
endif()

if(SLIC3R_BUILD_TESTS)
    add_executable(slic3r-shared-tests
            test/main.cpp

            test/Slic3r/App/AppConfigTests.cpp
            test/Slic3r/App/AppConfigInteractorTests.cpp
            test/Slic3r/App/AccountServiceSwitcherTests.cpp
            test/Slic3r/App/DialogNavigationTests.cpp
            test/Slic3r/App/LoadingProgressDialogTests.cpp
            test/Slic3r/App/StatusIndicatorTests.cpp
            test/Slic3r/App/AppSettingsAdvancedTests.cpp
            test/Slic3r/App/Browser/BrowserCookieTests.cpp
            test/Slic3r/App/Browser/ConnectPageAuthTests.cpp
            test/Slic3r/App/Browser/ConnectNavigationLockTests.cpp
            test/Slic3r/App/Browser/WebNotificationTests.cpp
            test/Slic3r/App/Browser/ConnectDownloadNotificationTests.cpp
            test/Slic3r/App/OpenFiles/OpenFilesDialogModelTests.cpp

            test/Slic3r/App/Lua/PluginBundleTests.cpp
            test/Slic3r/App/Lua/MarketplaceClientTests.cpp
            test/Slic3r/App/Lua/PluginDialogTests.cpp
            test/Slic3r/App/Lua/PluginTestUtils.hpp
            test/Slic3r/App/Lua/PluginTests.cpp
            test/Slic3r/App/Lua/PluginVisibilityTests.cpp

            test/Slic3r/App/Mcp/MainThreadToolExecutorTests.cpp
            test/Slic3r/App/Mcp/ToolGroupFixture.hpp
            test/Slic3r/App/Mcp/SceneToolGroupTests.cpp
            test/Slic3r/App/Mcp/SlicingToolGroupTests.cpp
            test/Slic3r/App/Mcp/ExportToolGroupTests.cpp
            test/Slic3r/App/Mcp/ProjectToolGroupTests.cpp
            test/Slic3r/App/Mcp/PresetToolGroupTests.cpp
            test/Slic3r/App/Mcp/ConfigToolGroupTests.cpp
            test/Slic3r/App/Mcp/ObjectConfigToolGroupTests.cpp
            test/Slic3r/App/Mcp/PaintingToolGroupTests.cpp
            test/Slic3r/App/Mcp/HeightRangeToolGroupTests.cpp
            test/Slic3r/App/Mcp/GCodePreviewToolGroupTests.cpp
            test/Slic3r/App/Mcp/ViewToolGroupTests.cpp
            test/Slic3r/App/Mcp/GCodeViewToolGroupTests.cpp
            test/Slic3r/App/Mcp/McpServerControllerTests.cpp
            test/Slic3r/App/Mcp/McpServerKeyStoreTests.cpp
            test/Slic3r/App/Mcp/McpServerStatusTextTests.cpp
            test/Slic3r/App/Mcp/McpClientConfigurationTests.cpp

            test/Slic3r/App/Config/CategoryUtilsTests.cpp
            test/Slic3r/App/Config/ConfigItemComboBoxTests.cpp
            test/Slic3r/App/Config/FavoriteButtonTests.cpp

            test/Slic3r/App/Undo/ToolStateSerializeTests.cpp

            test/Slic3r/App/Scene/Node.cpp
            test/Slic3r/App/Scene/Ray.cpp
            test/Slic3r/App/Scene/CameraTrackballControllerTests.cpp
            test/Slic3r/App/Scene/ClipperTests.cpp
            test/Slic3r/App/Scene/MouseBindingScheme.cpp

            test/Slic3r/App/Plater/SurfaceMesh.cpp
            test/Slic3r/App/Plater/MeshErrorsNotificationTests.cpp
            test/Slic3r/App/Plater/MeshErrorsOverlayTests.cpp

            test/Slic3r/App/PresetUpdater/PresetUpdaterControllerStateTests.cpp
            test/Slic3r/App/PresetUpdater/PresetUpdaterControllerTests.cpp


            test/Slic3r/Biz/ProjectInteractorTests.cpp
            test/Slic3r/Biz/BackupStoreTests.cpp
            test/Slic3r/Biz/ExportGcodeTests.cpp
            test/Slic3r/Biz/PrintHost/PrintHostPrusaConnectTests.cpp
            test/Slic3r/Biz/PrintHost/PrintHostPrusaConnectLocalTests.cpp
            test/Slic3r/Biz/ConnectPrinter/ConnectPrinterTests.cpp
            test/Slic3r/Biz/UserAccount/ConnectUtilsTests.cpp
            test/Slic3r/Biz/Scene/SceneInteractorTests.cpp
            test/Slic3r/Biz/SlaPointsOperationsTests.cpp
            test/Slic3r/Biz/Scene/VirtualBedPreviewTests.cpp
            test/Slic3r/Biz/Scene/MeshErrorsTests.cpp
            test/Slic3r/Biz/ObjectList/ObjectListSelectionTests.cpp
            test/Slic3r/Biz/FileDownloader/FileDownloaderJobTests.cpp
            test/Slic3r/Biz/Connect/ConnectFileDownloadRequestTests.cpp
            test/Slic3r/Biz/ObservableListSortFilterTests.cpp
            test/Slic3r/Biz/ObservableListTransformerTests.cpp
            test/Slic3r/Biz/ObservableListSearcherTests.cpp

        test/Slic3r/TestUtils/AppInstanceMessageHandlerScope.hpp
        test/Slic3r/TestUtils/DispatchUtils.hpp
        test/Slic3r/TestUtils/JobManagerScope.hpp
        test/Slic3r/TestUtils/MemorySecretStore.hpp
        test/Slic3r/TestUtils/ScopedThreadDispatcher.hpp


            test/Slic3r/Biz/Yaml/YamlTests.cpp
            test/Slic3r/Biz/Preset/IO/HwConfigDefLoaderTests.cpp
            test/Slic3r/Biz/Preset/IO/PresetLoaderTests.cpp
            test/Slic3r/Biz/Preset/IO/PresetMetadataLegacyLoaderTests.cpp
            test/Slic3r/Biz/Preset/IO/HwConfigConnectJsonTests.cpp
            test/Slic3r/Biz/Preset/IO/PresetSelectionStateTests.cpp
            test/Slic3r/Biz/Preset/PresetCollectionEvaluatorTests.cpp
            test/Slic3r/Biz/Preset/PresetEvaluatorTests.cpp
            test/Slic3r/Biz/Preset/HwConfigEvaluatorTests.cpp
            test/Slic3r/Biz/Preset/ConnectJsonTestUtils.cpp
            test/Slic3r/Biz/Preset/ConnectJsonTestUtils.hpp
            test/Slic3r/Biz/Preset/HwBundleEvaluatorTests.cpp
            test/Slic3r/Biz/Preset/ProjectPresetViewTests.cpp
            test/Slic3r/Biz/Preset/PresetInteractorTests.cpp
            test/Slic3r/Biz/Preset/ProjectInteractorFixtures.hpp
            test/Slic3r/Biz/Preset/PresetNameValidatorTests.cpp
            test/Slic3r/Biz/Preset/JsonUtilsTests.cpp

            test/Slic3r/Biz/Slicing/TestUtils.cpp
            test/Slic3r/Biz/Slicing/GCodeUtils.cpp
            test/Slic3r/Biz/Slicing/ActionsTests.cpp
            test/Slic3r/Biz/Slicing/ListenersTests.cpp
            test/Slic3r/Biz/Slicing/SLAObjectRequestTests.cpp
            test/Slic3r/Biz/Slicing/ThumbnailsTests.cpp

            test/Slic3r/Biz/Config/ConfigLegacyTests.cpp
            test/Slic3r/Biz/Config/ConfigLoadTests.cpp
            test/Slic3r/Biz/Config/ConfigRoundtripTests.cpp

            test/Slic3r/Biz/Config/HwConfigJsonTests.cpp
            test/Slic3r/Biz/Config/FeatureStructurizerTests.cpp

            test/Slic3r/Biz/ArrangeInteractorTests.cpp
            test/Slic3r/Biz/ProjectSettingsInteractorTests.cpp
            test/Slic3r/Biz/ExtruderInteractorTests.cpp
            test/Slic3r/Biz/VolumeReloadLogicTests.cpp
            test/Slic3r/Biz/FileLoadingLogicTests.cpp

            test/Slic3r/Biz/Utils/PathComponentTests.cpp
            test/Slic3r/Biz/Utils/LocalPathTests.cpp

            test/Slic3r/Biz/PresetUpdater/PresetUpdaterStageTests.cpp
            test/Slic3r/Biz/PresetUpdater/PresetUpdaterActionTests.cpp
            test/Slic3r/Biz/PresetUpdater/PresetUpdaterQueueTests.cpp
            test/Slic3r/Biz/PresetUpdater/PresetUpdaterTestFixture.hpp
            test/Slic3r/Biz/PresetUpdater/SemverTests.cpp
            test/Slic3r/Biz/PresetUpdater/TestPresetUpdaterListener.hpp
            test/Slic3r/Biz/PresetUpdater/TestPresetUpdaterListener.cpp

            test/Slic3r/Biz/Format/3MFTests.cpp
            test/Slic3r/Biz/Format/STEPTests.cpp

            test/Slic3r/Biz/BundleCacheTests.cpp

            test/Slic3r/Biz/FileOpen/ArchiveTestUtils.hpp
            test/Slic3r/Biz/FileOpen/ArchiveExtractionTests.cpp
            test/Slic3r/Biz/FileOpen/FileOpeningInteractorTests.cpp
            test/Slic3r/Biz/FileOpen/FileLoadJobTests.cpp

            test/Slic3r/Biz/MainThreadDialogProviderTests.cpp

        test/Slic3r/Biz/UserAccount/UserAccountSessionTests.cpp
        test/Slic3r/Biz/UserAccount/UserAccountPairingTests.cpp
        test/Slic3r/Biz/UserAccount/UserAccountTokenStoreTests.cpp
        test/Slic3r/Biz/Network/ServiceConfigTests.cpp
        test/Slic3r/Biz/Network/ServerTrustTests.cpp
        test/Slic3r/Biz/Network/UrlTests.cpp
        test/Slic3r/Biz/ConnectLocal/ConnectLocalDiscoveryTests.cpp

        test/Slic3r/Biz/AppVersion/AppVersionCheckTests.cpp

        test/Slic3r/App/CustomGCodeMigrationTests.cpp
        test/Slic3r/Biz/MatDb/MatDbClientTests.cpp
        test/Slic3r/Biz/MatDb/MatDbInteractorTests.cpp
    )
    target_include_directories(slic3r-shared-tests PRIVATE test src)

    target_link_libraries(slic3r-shared-tests PRIVATE slic3r-shared slic3r-test-utils slic3r-app-yoga-test-utils Catch2::Catch2)

    if (SLIC3R_ENABLE_WIN10_MESH_REPAIR)
        target_compile_definitions(slic3r-shared-tests PRIVATE SLIC3R_ENABLE_WIN10_MESH_REPAIR=$<BOOL:${SLIC3R_ENABLE_WIN10_MESH_REPAIR}>)
    endif()

    if (SLIC3R_ENABLE_FORMAT_STEP)
        add_dependencies(slic3r-shared-tests OCCTWrapper)
        target_compile_definitions(slic3r-shared-tests PRIVATE SLIC3R_ENABLE_FORMAT_STEP=$<BOOL:${SLIC3R_ENABLE_FORMAT_STEP}>)

        #Copy OCCTWrapper library next to the test executable so it can be loaded at runtime
        add_custom_command(TARGET slic3r-shared-tests POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_if_different
                $<TARGET_FILE:OCCTWrapper>
                $<TARGET_FILE_DIR:slic3r-shared-tests>
                COMMENT "Copying OCCTWrapper library for tests"
        )
    endif()

    set(TEST_DATA_DIR ${CMAKE_CURRENT_SOURCE_DIR}/test/data)
    file(TO_NATIVE_PATH "${TEST_DATA_DIR}" TEST_DATA_DIR)
    target_compile_definitions(slic3r-shared-tests PRIVATE TEST_DATA_DIR=R"\(${TEST_DATA_DIR}\)")

    add_test(NAME slic3r-shared-tests
            COMMAND slic3r-shared-tests ${CATCH_ALL_ARGS}
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    )

    if (WIN32)
        prusaslicer_copy_dlls(slic3r-shared-tests)
    endif ()
endif()
