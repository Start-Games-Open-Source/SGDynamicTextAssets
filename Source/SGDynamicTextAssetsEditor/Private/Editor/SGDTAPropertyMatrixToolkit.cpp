// Copyright Start Games, Inc. All Rights Reserved.

#include "Editor/SGDTAPropertyMatrixToolkit.h"

#include "Core/ISGDynamicTextAssetProvider.h"
#include "Core/SGDynamicTextAsset.h"
#include "Core/SGDynamicTextAssetTypeId.h"
#include "Core/SGDynamicTextAssetVersion.h"
#include "Editor/SGDTAEditorProxy.h"
#include "Editor/SGDTAOpenInstanceRegistry.h"
#include "Editor/SGDTABatchDialog.h"
#include "Editor/SGDTAEditorToolkit.h"
#include "Editor/SGDTAWritePipeline.h"
#include "Editor/SSGDTAPropertyMatrixPinTree.h"
#include "Management/SGDTAFileManager.h"
#include "Management/SGDynamicTextAssetRegistry.h"
#include "CoreGlobals.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Docking/TabManager.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Framework/Notifications/NotificationManager.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/PlatformFileManager.h"
#include "IDetailsView.h"
#include "Input/Events.h"
#include "Input/Reply.h"
#include "InputCoreTypes.h"
#include "IPropertyTable.h"
#include "IPropertyTableCell.h"
#include "IPropertyTableCellPresenter.h"
#include "IPropertyTableColumn.h"
#include "IPropertyTableCustomColumn.h"
#include "IPropertyTableRow.h"
#include "Layout/WidgetPath.h"
#include "Misc/App.h"
#include "Misc/CoreDelegates.h"
#include "Misc/DataValidation.h"
#include "Misc/ITransaction.h"
#include "Misc/Paths.h"
#include "Misc/MessageDialog.h"
#include "Misc/TransactionObjectEvent.h"
#include "Modules/ModuleManager.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "PropertyEditorModule.h"
#include "PropertyPath.h"
#include "PropertyPermissionList.h"
#include "RevisionControlStyle/RevisionControlStyle.h"
#include "Serialization/SGDTASerializer.h"
#include "SGDTAEditorLogs.h"
#include "Styling/AppStyle.h"
#include "Utilities/SGDTAEditorConstants.h"
#include "Utilities/SGDTASourceControl.h"
#include "UObject/Class.h"
#include "UObject/EnumProperty.h"
#include "UObject/ObjectKey.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/TextProperty.h"
#include "UObject/UObjectGlobals.h"
#include "UObject/UnrealType.h"
#include "UserInterface/PropertyTable/PropertyTableConstants.h"
#include "Widgets/Docking/SDockTab.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SEditableText.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Notifications/SNotificationList.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SCompoundWidget.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/ISlateEditableTextWidget.h"
#include "Widgets/Text/SMultiLineEditableText.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
    const FName MATRIX_GRID_TAB_ID(TEXT("SGDTAPropertyMatrix_Grid"));
    const FName MATRIX_PIN_TAB_ID(TEXT("SGDTAPropertyMatrix_PinnedColumns"));
    const FName MATRIX_DETAILS_TAB_ID(TEXT("SGDTAPropertyMatrix_Details"));
    const FName ROW_HEADER_COLUMN_ID(TEXT("RowHeader"));
    const FName OBJECT_NAME_COLUMN_ID(TEXT("ObjectName"));
    const FName DIRTY_COLUMN_ID(TEXT("SGDTA.Dirty"));
    const FName FORMAT_COLUMN_ID(TEXT("SGDTA.Format"));

    FString GetDisplayFilePath(const FString& FilePath)
    {
        const FString absolutePath = FPaths::ConvertRelativePathToFull(FilePath);
        const FString contentDir = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir());
        if (FPaths::IsUnderDirectory(absolutePath, contentDir))
        {
            FString relativePath = absolutePath;
            FPaths::MakePathRelativeTo(relativePath, *contentDir);
            return relativePath;
        }

        return absolutePath;
    }

    FString GetMatrixUserFacingId(const FSGDTAOpenInstance& Instance)
    {
        const ISGDynamicTextAssetProvider* provider = Cast<ISGDynamicTextAssetProvider>(Instance.GetEditedObject());
        return provider ? provider->GetUserFacingId() : FString();
    }

    /** Keeps Esc local to this matrix, including when one of its tabs is undocked. */
    class SSGDTAMatrixTabContent final : public SCompoundWidget
    {
    public:
        DECLARE_DELEGATE_RetVal(TSharedPtr<IPropertyTableCell>, FGetGridCell);
        DECLARE_DELEGATE_RetVal(FReply, FOnDeselect);

        SLATE_BEGIN_ARGS(SSGDTAMatrixTabContent)
        { }
            SLATE_EVENT(FGetGridCell, GetGridCell)
            SLATE_EVENT(FOnDeselect, OnDeselect)
            SLATE_DEFAULT_SLOT(FArguments, Content)
        SLATE_END_ARGS()

        /** Only the grid tab supplies a cell getter. The other tabs host generated property editors. */
        void Construct(const FArguments& InArgs)
        {
            GetGridCell = InArgs._GetGridCell;
            OnDeselect = InArgs._OnDeselect;
            ChildSlot[InArgs._Content.Widget];
        }

        // SWidget overrides
        virtual bool SupportsKeyboardFocus() const override { return !GetGridCell.IsBound(); }

        virtual void OnFocusChanging(const FWeakWidgetPath& PreviousFocusPath, const FWidgetPath& NewWidgetPath,
            const FFocusEvent& Event) override
        {
            if (!EditorFocus.IsValid())
            {
                return;
            }
            if (!PreviousFocusPath.IsValid())
            {
                return;
            }
            if (PreviousFocusPath.GetLastWidget() != EditorFocus)
            {
                return;
            }

            EditorFocus.Reset();
            if (Event.GetCause() != EFocusCause::Cleared)
            {
                return;
            }
            if (!NewWidgetPath.ContainsWidget(this))
            {
                return;
            }

            // Native boxes focus an ancestor on Esc. Keep focus outside the row before it is rebuilt.
            if (PreviousFocusPath.ContainsWidget(&NewWidgetPath.GetLastWidget().Get()))
            {
                FSlateApplication::Get().SetUserFocus(Event.GetUser(), NewWidgetPath.GetPathDownTo(SharedThis(this)),
                    EFocusCause::Cleared);
            }
        }

        virtual FReply OnPreviewKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override
        {
            if (Event.GetKey() != EKeys::Escape)
            {
                return FReply::Unhandled();
            }

            const bool bEligible = CanHandleEscape(Event);
            if (Event.IsRepeat())
            {
                return bEligible ? FReply::Handled() : FReply::Unhandled();
            }

            bCanDeselect = false;
            EditingCell.Reset();
            EditorFocus.Reset();
            if (!bEligible)
            {
                return FReply::Unhandled();
            }

            const TSharedPtr<SWidget> focus = FSlateApplication::Get().GetUserFocusedWidget(Event.GetUserIndex());
            const bool bTextEditor = focus.IsValid() && PrepareTextEditor(*focus);

            // UE exits the cell before bubbling Esc, even when it returns an unhandled reply.
            if (GetGridCell.IsBound())
            {
                const TSharedPtr<IPropertyTableCell> cell = GetGridCell.Execute();
                if (cell.IsValid() && cell->InEditMode())
                {
                    EditingCell = cell;
                }
            }
            else if (bTextEditor)
            {
                EditorFocus = focus;
            }

            bCanDeselect = !EditingCell.IsValid() && !EditorFocus.IsValid();
            return FReply::Unhandled();
        }

        virtual FReply OnKeyDown(const FGeometry& Geometry, const FKeyEvent& Event) override
        {
            if (Event.GetKey() != EKeys::Escape)
            {
                return SCompoundWidget::OnKeyDown(Geometry, Event);
            }
            if (Event.IsRepeat())
            {
                return FReply::Unhandled();
            }
            if (bCanDeselect && OnDeselect.IsBound())
            {
                return OnDeselect.Execute();
            }
            return LeaveEditor(Event);
        }

        virtual FReply OnKeyUp(const FGeometry& Geometry, const FKeyEvent& Event) override
        {
            // Native text controls can consume key-down to revert text or focus their parent box.
            if (Event.GetKey() == EKeys::Escape)
            {
                if (CanHandleEscape(Event))
                {
                    return LeaveEditor(Event);
                }
                EditingCell.Reset();
                EditorFocus.Reset();
            }
            return SCompoundWidget::OnKeyUp(Geometry, Event);
        }
        // ~SWidget overrides

    private:
        static bool CanHandleEscape(const FKeyEvent& Event)
        {
            if (Event.GetModifierKeys().AnyModifiersDown())
            {
                return false;
            }
            FSlateApplication& slate = FSlateApplication::Get();
            if (slate.AnyMenusVisible())
            {
                return false;
            }
            return !slate.HasUserMouseCapture(Event.GetUserIndex());
        }

        template<typename TextWidget>
        static void ClearSelectionForRevert(TextWidget& Editor)
        {
            // Slate otherwise spends Esc on the selection instead of reverting the pending text.
            const ISlateEditableTextWidget& text = Editor;
            if (text.ShouldRevertTextOnEscape() && Editor.AnyTextSelected())
            {
                Editor.ClearSelection();
            }
        }

        static bool PrepareTextEditor(SWidget& Focus)
        {
            if (Focus.GetType() == TEXT("SEditableText"))
            {
                ClearSelectionForRevert(static_cast<SEditableText&>(Focus));
                return true;
            }
            if (Focus.GetType() == TEXT("SMultiLineEditableText"))
            {
                ClearSelectionForRevert(static_cast<SMultiLineEditableText&>(Focus));
                return true;
            }
            return false;
        }

        FReply LeaveEditor(const FKeyEvent& Event)
        {
            if (const TSharedPtr<IPropertyTableCell> cell = EditingCell.Pin())
            {
                EditingCell.Reset();
                if (!GetGridCell.IsBound())
                {
                    return FReply::Unhandled();
                }
                if (cell != GetGridCell.Execute())
                {
                    return FReply::Unhandled();
                }
                if (cell->InEditMode())
                {
                    cell->ExitEditMode();
                }
                return FReply::Handled().SetUserFocus(ChildSlot.GetWidget(), EFocusCause::Cleared);
            }

            const TSharedPtr<SWidget> focus = EditorFocus.Pin();
            EditorFocus.Reset();
            if (focus.IsValid() && focus->HasUserFocus(Event.GetUserIndex()).IsSet())
            {
                return FReply::Handled().SetUserFocus(SharedThis(this), EFocusCause::Cleared);
            }
            return FReply::Unhandled();
        }

        FGetGridCell GetGridCell = {};
        FOnDeselect OnDeselect = {};
        TWeakPtr<IPropertyTableCell> EditingCell = {};
        TWeakPtr<SWidget> EditorFocus = {};
        uint8 bCanDeselect : 1 = false;
    };

    /** Read-only row metadata. Only selectable cells can enter the grid's copy mode. */
    class FSGDTAMatrixMetadataCell final : public IPropertyTableCell, public TSharedFromThis<FSGDTAMatrixMetadataCell>
    {
    public:
        FSGDTAMatrixMetadataCell(const TSharedRef<IPropertyTableColumn>& InColumn,
            const TSharedRef<IPropertyTableRow>& InRow, const FText& InLabel)
            : Column(InColumn), Row(InRow), Label(InLabel)
        {
        }

        // IPropertyTableCell interface
        virtual void Refresh() override {}
        virtual bool IsReadOnly() const override { return true; }
        virtual bool IsBound() const override { return GetObject().IsValid(); }
        virtual bool InEditMode() const override { return bInEditMode; }
        virtual bool IsValid() const override { return Column.IsValid() && IsBound(); }
        virtual FString GetValueAsString() const override { return Label.ToString(); }
        virtual FText GetValueAsText() const override { return Label; }
        virtual void SetValueFromString(const FString&) override {}
        virtual TWeakObjectPtr<UObject> GetObject() const override { return Row->GetDataSource()->AsUObject(); }
        virtual TSharedPtr<FPropertyNode> GetNode() const override { return nullptr; }
        virtual TSharedRef<IPropertyTableColumn> GetColumn() const override { return Column.Pin().ToSharedRef(); }
        virtual TSharedRef<IPropertyTableRow> GetRow() const override { return Row; }
        virtual TSharedRef<IPropertyTable> GetTable() const override { return Row->GetTable(); }
        virtual TSharedPtr<IPropertyHandle> GetPropertyHandle() const override { return nullptr; }

        virtual void EnterEditMode() override
        {
            if (!bInEditMode && GetColumn()->CanSelectCells())
            {
                GetTable()->SetCurrentCell(AsShared());
                bInEditMode = true;
                EnteredEditMode.Broadcast();
            }
        }

        virtual void ExitEditMode() override
        {
            if (bInEditMode)
            {
                bInEditMode = false;
                ExitedEditMode.Broadcast();
            }
        }

        virtual FEnteredEditModeEvent& OnEnteredEditMode() override { return EnteredEditMode; }
        virtual FExitedEditModeEvent& OnExitedEditMode() override { return ExitedEditMode; }
        // ~IPropertyTableCell interface

    private:
        TWeakPtr<IPropertyTableColumn> Column;
        TSharedRef<IPropertyTableRow> Row;
        FText Label;
        FEnteredEditModeEvent EnteredEditMode;
        FExitedEditModeEvent ExitedEditMode;
        uint8 bInEditMode : 1 = false;
    };

    /** Name's data source has no property path, so UE skips the property lookup for both metadata columns. */
    class FSGDTAMatrixMetadataColumn final : public IPropertyTableColumn, public TSharedFromThis<FSGDTAMatrixMetadataColumn>
    {
    public:
        FSGDTAMatrixMetadataColumn(FName InColumnId, const TSharedRef<IPropertyTableColumn>& InNameColumn,
            const TArray<TSharedPtr<FSGDTAOpenInstanceHandle>>& Handles)
            : NameColumn(InNameColumn), ColumnId(InColumnId)
        {
            if (ColumnId != FORMAT_COLUMN_ID)
            {
                return;
            }

            for (const TSharedPtr<FSGDTAOpenInstanceHandle>& handle : Handles)
            {
                const TSharedPtr<FSGDTAOpenInstance> instance = handle.IsValid() ? handle->GetInstance() : nullptr;
                UObject* object = instance.IsValid() ? instance->GetEditedObject() : nullptr;
                if (!IsValid(object))
                {
                    continue;
                }
                if (const TSharedPtr<ISGDynamicTextAssetSerializer> serializer =
                    FSGDynamicTextAssetFileManager::FindSerializerForFile(instance->GetPathKey()))
                {
                    Labels.Add(object, serializer->GetFormatName());
                }
            }
        }

        // IPropertyTableColumn interface
        virtual FName GetId() const override { return ColumnId; }
        virtual FText GetDisplayName() const override
        {
            return ColumnId == FORMAT_COLUMN_ID ? INVTEXT("Format") : FText::GetEmpty();
        }

        virtual TSharedRef<IDataSource> GetDataSource() const override { return NameColumn->GetDataSource(); }
        virtual TSharedRef<FPropertyPath> GetPartialPath() const override { return NameColumn->GetPartialPath(); }
        virtual TSharedRef<IPropertyTable> GetTable() const override { return NameColumn->GetTable(); }

        virtual TSharedRef<IPropertyTableCell> GetCell(const TSharedRef<IPropertyTableRow>& Row) override
        {
            if (const TSharedRef<IPropertyTableCell>* cell = Cells.Find(Row))
            {
                return *cell;
            }
            const FText label = Labels.FindRef(Row->GetDataSource()->AsUObject().Get());
            return Cells.Add(Row, MakeShared<FSGDTAMatrixMetadataCell>(AsShared(), Row, label));
        }

        virtual void RemoveCellsForRow(const TSharedRef<IPropertyTableRow>& Row) override { Cells.Remove(Row); }
        virtual bool CanSelectCells() const override { return ColumnId == FORMAT_COLUMN_ID; }
        virtual EPropertyTableColumnSizeMode::Type GetSizeMode() const override { return EPropertyTableColumnSizeMode::Fixed; }
        virtual void SetSizeMode(EPropertyTableColumnSizeMode::Type) override {}
        virtual float GetWidth() const override { return ColumnId == FORMAT_COLUMN_ID ? 76.0f : 24.0f; }
        virtual void SetWidth(float) override {}
        virtual bool IsHidden() const override { return bHidden; }
        virtual void SetHidden(bool bInHidden) override { bHidden = bInHidden; }
        virtual bool IsFrozen() const override { return true; }
        virtual void SetFrozen(bool) override {}
        virtual bool CanSortBy() const override { return false; }
        virtual void Sort(TArray<TSharedRef<IPropertyTableRow>>&, EColumnSortMode::Type,
            const TSharedPtr<IPropertyTableColumn>&, EColumnSortMode::Type) override {}
        virtual TSharedPtr<FCompareRowByColumnBase> GetPropertySorter(const FProperty*, EColumnSortMode::Type) override
        {
            return nullptr;
        }
        virtual void Tick() override {}
        virtual FFrozenStateChanged* OnFrozenStateChanged() override { return &FrozenStateChanged; }
        // ~IPropertyTableColumn interface

    private:
        TSharedRef<IPropertyTableColumn> NameColumn;
        TMap<TObjectKey<UObject>, FText> Labels = {};
        TMap<TSharedRef<IPropertyTableRow>, TSharedRef<IPropertyTableCell>> Cells = {};
        FFrozenStateChanged FrozenStateChanged;
        FName ColumnId = NAME_None;
        uint8 bHidden : 1 = false;
    };

    bool IsArrayBreadcrumb(const FPropertyPath& Root)
    {
        return Root.IsValid() && CastField<FArrayProperty>(Root.GetLeafMostProperty().Property.Get());
    }

    void EnsureMetadataColumns(IPropertyTable& Table, const TArray<TSharedPtr<FSGDTAOpenInstanceHandle>>& Handles)
    {
        // AddColumn appends. Restore Name and any generated columns intact after the gutter and Format.
        TSharedPtr<IPropertyTableColumn> rowHeader;
        TArray<TSharedRef<IPropertyTableColumn>> tail;
        for (const TSharedRef<IPropertyTableColumn>& column : Table.GetColumns())
        {
            if (column->GetId() == FORMAT_COLUMN_ID)
            {
                return;
            }
            if (column->GetId() == ROW_HEADER_COLUMN_ID)
            {
                rowHeader = column;
                continue;
            }
            if (tail.IsEmpty() && column->GetId() != OBJECT_NAME_COLUMN_ID)
            {
                continue;
            }
            tail.Add(column);
        }
        if (tail.IsEmpty())
        {
            return;
        }

        for (const TSharedRef<IPropertyTableColumn>& column : tail)
        {
            Table.RemoveColumn(column);
        }

        // UE's row header owns the array element menu, but its package flag cannot identify dirty DTAs.
        if (rowHeader.IsValid() && !IsArrayBreadcrumb(*Table.GetRootPath()))
        {
            Table.RemoveColumn(rowHeader.ToSharedRef());
            Table.AddColumn(MakeShared<FSGDTAMatrixMetadataColumn>(DIRTY_COLUMN_ID, tail[0], Handles));
        }
        Table.AddColumn(MakeShared<FSGDTAMatrixMetadataColumn>(FORMAT_COLUMN_ID, tail[0], Handles));
        for (const TSharedRef<IPropertyTableColumn>& column : tail)
        {
            Table.AddColumn(column);
        }
    }

    /** Only Format and Name allow focus and copying. The gutter is display-only. */
    class FSGDTAMatrixRowPresenter final : public IPropertyTableCellPresenter
    {
    public:
        FSGDTAMatrixRowPresenter(const FText& InLabel, const TSharedPtr<FSGDTAOpenInstance>& InInstance,
            const TSharedRef<TSet<FString>>& InValidationProblemPaths,
            const TSharedRef<TMap<FString, FText>>& InSaveReasonByPath,
            FName InColumnId)
            : Label(InLabel)
            , FilePath(InInstance.IsValid() ? FText::FromString(InInstance->GetPathKey()) : FText::GetEmpty())
            , Instance(InInstance)
            , ValidationProblemPaths(InValidationProblemPaths)
            , SaveReasonByPath(InSaveReasonByPath)
            , ColumnId(InColumnId)
        {
        }

        // IPropertyTableCellPresenter interface
        virtual TSharedRef<SWidget> ConstructDisplayWidget() override
        {
            if (ColumnId == DIRTY_COLUMN_ID)
            {
                return CreateDirtyIndicator();
            }
            return CreateContents(SNew(STextBlock)
                .Font(FAppStyle::GetFontStyle(PropertyTableConstants::NormalFontStyle))
                .Text(Label));
        }

        virtual TSharedRef<SWidget> ConstructEditModeCellWidget() override
        {
            if (!HasReadOnlyEditMode())
            {
                return SNullWidget::NullWidget;
            }
            SAssignNew(FocusWidget, SEditableTextBox)
                .IsReadOnly(true)
                .Font(FAppStyle::GetFontStyle(PropertyTableConstants::NormalFontStyle))
                .Text(Label)
                .ToolTipText(FilePath);
            return CreateContents(FocusWidget);
        }

        virtual TSharedRef<SWidget> WidgetToFocusOnEdit() override { return FocusWidget; }
        virtual bool HasReadOnlyEditMode() override { return ColumnId != DIRTY_COLUMN_ID; }
        virtual bool RequiresDropDown() override { return false; }
        virtual TSharedRef<SWidget> ConstructEditModeDropDownWidget() override { return SNullWidget::NullWidget; }
        virtual FString GetValueAsString() override { return Label.ToString(); }
        virtual FText GetValueAsText() override { return Label; }
        // ~IPropertyTableCellPresenter interface

    private:
        TSharedRef<SWidget> CreateDirtyIndicator() const
        {
            return SNew(SBox)
                .HeightOverride(20.0f)
                .HAlign(HAlign_Center)
                .VAlign(VAlign_Center)
                [
                    SNew(SImage)
                    .Image(FAppStyle::GetBrush(TEXT("Icons.DirtyBadge")))
                    .DesiredSizeOverride(FVector2D(16.0f, 16.0f))
                    .ColorAndOpacity(FSlateColor::UseForeground())
                    .ToolTipText_Lambda([weakInstance = Instance, reasons = SaveReasonByPath]()
                    {
                        const TSharedPtr<FSGDTAOpenInstance> instance = weakInstance.Pin();
                        if (instance.IsValid())
                        {
                            if (const FText* reason = reasons->Find(instance->GetPathKey()))
                            {
                                return *reason;
                            }
                        }
                        return INVTEXT("Unsaved changes");
                    })
                    .Visibility_Lambda([weakInstance = Instance]()
                    {
                        const TSharedPtr<FSGDTAOpenInstance> instance = weakInstance.Pin();
                        return instance.IsValid() && instance->IsDirty() ? EVisibility::Visible : EVisibility::Hidden;
                    })
                ];
        }

        TSharedRef<SWidget> CreateContents(TSharedRef<SWidget> LabelWidget) const
        {
            const bool bIsFormat = ColumnId == FORMAT_COLUMN_ID;
            if (bIsFormat && !Label.IsEmpty())
            {
                LabelWidget = SNew(SBorder)
                    .BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
                    .HAlign(HAlign_Center)
                    .Padding(FMargin(4.0f, 1.0f))
                    [
                        LabelWidget
                    ];
            }
            return SNew(SBox)
                .VAlign(VAlign_Center)
                .Padding(bIsFormat ? FMargin(6.0f, 0.0f) : FMargin(4.0f, 0.0f, 2.0f, 0.0f))
                .ToolTipText_Lambda([weakInstance = Instance, reasons = SaveReasonByPath, fallback = FilePath]()
                {
                    const TSharedPtr<FSGDTAOpenInstance> instance = weakInstance.Pin();
                    if (instance.IsValid())
                    {
                        if (const FText* reason = reasons->Find(instance->GetPathKey()))
                        {
                            return *reason;
                        }
                    }
                    return fallback;
                })
                [
                    bIsFormat ? LabelWidget : CreateNameContents(LabelWidget)
                ];
        }

        TSharedRef<SWidget> CreateNameContents(TSharedRef<SWidget> LabelWidget) const
        {
            return SNew(SHorizontalBox)
                + SHorizontalBox::Slot()
                .FillWidth(1.0f)
                .VAlign(VAlign_Center)
                [
                    LabelWidget
                ]
                + SHorizontalBox::Slot()
                .AutoWidth()
                .VAlign(VAlign_Center)
                [
                    SNew(SImage)
                    .Image(FAppStyle::GetBrush(TEXT("Icons.WarningWithColor")))
                    .ToolTipText(INVTEXT("Validation reported a problem"))
                    .Visibility_Lambda([weakInstance = Instance, problems = ValidationProblemPaths]()
                    {
                        const TSharedPtr<FSGDTAOpenInstance> instance = weakInstance.Pin();
                        return instance.IsValid() && problems->Contains(instance->GetPathKey())
                            ? EVisibility::Visible : EVisibility::Collapsed;
                    })
                ];
        }

        FText Label = FText::GetEmpty();
        FText FilePath = FText::GetEmpty();
        TSharedRef<SWidget> FocusWidget = SNullWidget::NullWidget;
        TWeakPtr<FSGDTAOpenInstance> Instance = {};
        TSharedRef<TSet<FString>> ValidationProblemPaths;
        TSharedRef<TMap<FString, FText>> SaveReasonByPath;
        FName ColumnId = NAME_None;
    };

    /** Supplies the gutter, Format and native Name presenters without intercepting property editors. */
    class FSGDTAMatrixRowCustomization final : public IPropertyTableCustomColumn
    {
    public:
        FSGDTAMatrixRowCustomization(const TArray<TSharedPtr<FSGDTAOpenInstanceHandle>>& Handles,
            const TSharedRef<TSet<FString>>& InValidationProblemPaths,
            const TSharedRef<TMap<FString, FText>>& InSaveReasonByPath)
            : ValidationProblemPaths(InValidationProblemPaths)
            , SaveReasonByPath(InSaveReasonByPath)
        {
            for (const TSharedPtr<FSGDTAOpenInstanceHandle>& handle : Handles)
            {
                if (handle.IsValid())
                {
                    Instances.Add(handle->GetInstance());
                }
            }
        }

        // IPropertyTableCustomColumn interface
        virtual bool Supports(const TSharedRef<IPropertyTableColumn>& Column,
            const TSharedRef<IPropertyTableUtilities>& Utilities) const override
        {
            if (Column->GetId() == DIRTY_COLUMN_ID)
            {
                return true;
            }
            if (Column->GetId() == FORMAT_COLUMN_ID)
            {
                return true;
            }
            return Column->GetId() == OBJECT_NAME_COLUMN_ID;
        }

        virtual TSharedPtr<SWidget> CreateColumnLabel(const TSharedRef<IPropertyTableColumn>& Column,
            const TSharedRef<IPropertyTableUtilities>& Utilities, const FName& Style) const override
        {
            if (Column->GetId() == DIRTY_COLUMN_ID)
            {
                return SNew(SImage)
                    .Image(FAppStyle::GetBrush(TEXT("Icons.Save")))
                    .DesiredSizeOverride(FVector2D(16.0f, 16.0f))
                    .ColorAndOpacity(FSlateColor::UseForeground());
            }
            return nullptr;
        }

        virtual TSharedPtr<IPropertyTableCellPresenter> CreateCellPresenter(const TSharedRef<IPropertyTableCell>& Cell,
            const TSharedRef<IPropertyTableUtilities>& Utilities, const FName& Style) const override
        {
            UObject* object = Cell->GetObject().Get();
            const TSharedPtr<FSGDTAOpenInstance> instance = FindInstance(object);
            const FName columnId = Cell->GetColumn()->GetId();
            if (columnId != OBJECT_NAME_COLUMN_ID)
            {
                // Even blank metadata needs a presenter. UE's text fallback requires a property node.
                return MakeShared<FSGDTAMatrixRowPresenter>(
                    Cell->GetValueAsText(), instance, ValidationProblemPaths, SaveReasonByPath, columnId);
            }

            if (!instance.IsValid())
            {
                return nullptr;
            }
            FString label = GetMatrixUserFacingId(*instance);
            if (label.IsEmpty())
            {
                label = FPaths::GetCleanFilename(instance->GetPathKey());
            }
            const TSharedRef<FPropertyPath> rowPath = Cell->GetRow()->GetPartialPath();
            if (rowPath->IsValid())
            {
                label += TEXT(" -> ") + rowPath->ToString();
            }
            return MakeShared<FSGDTAMatrixRowPresenter>(
                FText::FromString(label), instance, ValidationProblemPaths, SaveReasonByPath, columnId);
        }
        // ~IPropertyTableCustomColumn interface

    private:
        TSharedPtr<FSGDTAOpenInstance> FindInstance(const UObject* Object) const
        {
            for (const TWeakPtr<FSGDTAOpenInstance>& weakInstance : Instances)
            {
                const TSharedPtr<FSGDTAOpenInstance> instance = weakInstance.Pin();
                if (instance.IsValid() && instance->GetEditedObject() == Object)
                {
                    return instance;
                }
            }
            return nullptr;
        }

        TArray<TWeakPtr<FSGDTAOpenInstance>> Instances = {};
        TSharedRef<TSet<FString>> ValidationProblemPaths;
        TSharedRef<TMap<FString, FText>> SaveReasonByPath;
    };

    FString NormalizeMatrixPath(const FString& FilePath)
    {
        FString absolutePath = FilePath;
        absolutePath.TrimStartAndEndInline();
        if (absolutePath.IsEmpty())
        {
            return FString();
        }

        if (FPaths::IsRelative(absolutePath))
        {
            absolutePath = FPaths::ConvertRelativePathToFull(FPaths::ProjectDir(), absolutePath);
        }

        return FSGDTAOpenInstanceRegistry::MakePathKey(absolutePath);
    }

    TSet<FString> GetMatrixPathKeys(const TArray<TSharedPtr<FSGDTAOpenInstanceHandle>>& Handles)
    {
        TSet<FString> pathKeys;
        pathKeys.Reserve(Handles.Num());
        for (const TSharedPtr<FSGDTAOpenInstanceHandle>& handle : Handles)
        {
            const TSharedPtr<FSGDTAOpenInstance> instance = handle.IsValid() ? handle->GetInstance() : nullptr;
            if (instance.IsValid() && IsValid(instance->GetEditedObject()))
            {
                pathKeys.Add(instance->GetPathKey());
            }
        }
        return pathKeys;
    }

    TSet<TObjectKey<UObject>> GetSelectedMatrixObjects(const TSet<TSharedRef<IPropertyTableRow>>& SelectedRows)
    {
        TSet<TObjectKey<UObject>> objects;
        objects.Reserve(SelectedRows.Num());
        for (const TSharedRef<IPropertyTableRow>& row : SelectedRows)
        {
            UObject* object = row->GetDataSource()->AsUObject().Get();
            if (IsValid(object))
            {
                objects.Add(TObjectKey<UObject>(object));
            }
        }
        return objects;
    }

    /**
     * Returns the matrix-held instance of each selected DTA once: visible rows in grid order, then selected rows
     * hidden by property breadcrumbs in handle order. Selected rows the matrix does not hold are left out.
     */
    TArray<TSharedRef<FSGDTAOpenInstance>> GetSelectedMatrixInstances(IPropertyTable& Table,
        const TArray<TSharedPtr<FSGDTAOpenInstanceHandle>>& Handles)
    {
        TArray<TSharedRef<FSGDTAOpenInstance>> selectedInstances;
        const TSet<TObjectKey<UObject>> selectedObjects = GetSelectedMatrixObjects(Table.GetSelectedRows());
        if (selectedObjects.IsEmpty())
        {
            return selectedInstances;
        }

        TMap<TObjectKey<UObject>, TSharedPtr<FSGDTAOpenInstance>> pending;
        for (const TSharedPtr<FSGDTAOpenInstanceHandle>& handle : Handles)
        {
            const TSharedPtr<FSGDTAOpenInstance> instance = handle.IsValid() ? handle->GetInstance() : nullptr;
            if (!instance.IsValid())
            {
                continue;
            }

            const TObjectKey<UObject> objectKey(instance->GetEditedObject());
            if (selectedObjects.Contains(objectKey))
            {
                pending.Add(objectKey, instance);
            }
        }

        // A breadcrumb can show several array elements belonging to the same object.
        selectedInstances.Reserve(pending.Num());
        const auto appendSelectedObject = [&pending, &selectedInstances](UObject* Object)
        {
            TSharedPtr<FSGDTAOpenInstance> instance;
            if (IsValid(Object) && pending.RemoveAndCopyValue(TObjectKey<UObject>(Object), instance))
            {
                selectedInstances.Emplace(instance.ToSharedRef());
            }
        };

        for (const TSharedRef<IPropertyTableRow>& row : Table.GetRows())
        {
            appendSelectedObject(row->GetDataSource()->AsUObject().Get());
        }

        for (const TSharedPtr<FSGDTAOpenInstanceHandle>& handle : Handles)
        {
            if (pending.IsEmpty())
            {
                break;
            }
            const TSharedPtr<FSGDTAOpenInstance> instance = handle.IsValid() ? handle->GetInstance() : nullptr;
            appendSelectedObject(instance.IsValid() ? instance->GetEditedObject() : nullptr);
        }
        return selectedInstances;
    }

    TSharedPtr<FSGDTAOpenInstance> GetDirtyMatrixInstance(const TSharedPtr<FSGDTAOpenInstanceHandle>& Handle)
    {
        const TSharedPtr<FSGDTAOpenInstance> instance = Handle.IsValid() ? Handle->GetInstance() : nullptr;
        if (!instance.IsValid())
        {
            return nullptr;
        }
        return instance->IsDirty() && IsValid(instance->GetEditedObject()) ? instance : nullptr;
    }

    bool ShouldRefreshResetIndicators(const FPropertyChangedEvent& Event)
    {
        // Undo bypasses property-node invalidation. Reset only invalidates the originating editor.
        if (GIsTransacting)
        {
            return true;
        }
        return (Event.ChangeType & EPropertyChangeType::ResetToDefault) != 0;
    }

    bool IsEditableMatrixPath(const TSharedRef<FPropertyPath>& Path)
    {
        if (!Path->IsValid())
        {
            return false;
        }

        for (int32 index = 0; index < Path->GetNumProperties(); ++index)
        {
            if (!Path->GetPropertyInfo(index).Property.IsValid())
            {
                return false;
            }
        }

        const FProperty* root = Path->GetRootProperty().Property.Get();
        if (!root->HasAnyPropertyFlags(CPF_Edit))
        {
            return false;
        }

        if (root->HasAnyPropertyFlags(CPF_EditConst | CPF_DisableEditOnInstance))
        {
            return false;
        }

        return !Path->GetLeafMostProperty().Property->HasAnyPropertyFlags(CPF_EditConst);
    }

    bool IsEditableDTAColumnProperty(const FProperty* Property)
    {
        if (!Property)
        {
            return false;
        }

        if (!Property->HasAnyPropertyFlags(CPF_Edit))
        {
            return false;
        }

        if (Property->HasAnyPropertyFlags(CPF_EditConst | CPF_DisableEditOnInstance))
        {
            return false;
        }

        // Default paths have no element index, so UE gives fixed arrays an array handle.
        if (Property->ArrayDim != 1)
        {
            return false;
        }

        if (const FNumericProperty* numericProperty = CastField<const FNumericProperty>(Property))
        {
            // UE 5.6's table creates integer and float editors, but not a double editor.
            if (numericProperty->IsInteger())
            {
                return true;
            }
            return Property->IsA<FFloatProperty>();
        }

        if (Property->IsA<FEnumProperty>())
        {
            return true;
        }

        if (Property->IsA<FStrProperty>())
        {
            return true;
        }

        if (Property->IsA<FNameProperty>())
        {
            if (Property->GetFName() != NAME_InitialState)
            {
                return true;
            }
            return Property->HasMetaData(TEXT("GetOptions"));
        }

        if (Property->IsA<FTextProperty>())
        {
            return true;
        }

        if (Property->IsA<FBoolProperty>())
        {
            return true;
        }

        if (const FStructProperty* structProperty = CastField<const FStructProperty>(Property))
        {
            if (structProperty->Struct->GetFName() == NAME_Color)
            {
                return true;
            }

            if (structProperty->Struct->GetFName() == NAME_LinearColor)
            {
                return true;
            }

            return structProperty->Struct == TBaseStructure<FDateTime>::Get();
        }

        if (Property->IsA<FObjectPropertyBase>())
        {
            if (!Property->HasAnyPropertyFlags(CPF_InstancedReference))
            {
                return true;
            }

            if (Property->IsA<FObjectProperty>() && Property->HasMetaData(TEXT("SupportsDynamicInstance")))
            {
                return true;
            }
        }
        else if (!Property->IsA<FInterfaceProperty>())
        {
            return false;
        }

        return Property->HasMetaData(TEXT("EditInline")) && !Property->HasMetaData(TEXT("NoEditInline"));
    }
}

TArray<TWeakPtr<FSGDTAPropertyMatrixToolkit>> FSGDTAPropertyMatrixToolkit::OPEN_MATRICES;

/** A modal decision applies to the displayed edit, not a newer edit or a replacement at the same path. */
struct FSGDTAPropertyMatrixToolkit::FDirtyRow
{
    explicit FDirtyRow(const TSharedRef<FSGDTAOpenInstance>& InInstance)
        : Instance(InInstance), PathKey(InInstance->GetPathKey()), Revision(InInstance->GetRevision())
    {
    }

    bool IsPending() const
    {
        if (!Instance->IsDirty())
        {
            return false;
        }
        return FSGDTAOpenInstanceRegistry::IsAvailable() && FSGDTAOpenInstanceRegistry::Get().FindInstance(PathKey) == Instance;
    }

    bool IsCurrent() const
    {
        return Instance->GetRevision() == Revision && IsPending();
    }

    TSharedRef<FSGDTAOpenInstance> Instance;
    FString PathKey;
    uint32 Revision;
};

FSGDTAPropertyMatrixToolkit::FSGDTAPropertyMatrixToolkit()
{
}

FSGDTAPropertyMatrixToolkit::~FSGDTAPropertyMatrixToolkit()
{
    ReleaseRegistryHolds();
}

TArray<FString> FSGDTAPropertyMatrixToolkit::OpenPropertyMatrix(const TArray<FString>& FilePaths)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(FSGDTAPropertyMatrixToolkit::OpenPropertyMatrix);

    TArray<FString> pathKeys;
    TArray<FString> skippedFiles;
    for (const FString& filePath : FilePaths)
    {
        const FString pathKey = NormalizeMatrixPath(filePath);
        if (pathKey.IsEmpty())
        {
            skippedFiles.Add(TEXT("Empty path: no file path was supplied."));
            continue;
        }

        pathKeys.AddUnique(pathKey);
    }

    if (!FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        for (const FString& pathKey : pathKeys)
        {
            skippedFiles.Add(FString::Printf(TEXT("%s: The DTA open-instance registry is unavailable."), *pathKey));
        }
        return skippedFiles;
    }

    TArray<TSharedPtr<FSGDTAOpenInstanceHandle>> handles;
    handles.Reserve(pathKeys.Num());
    FSGDTAOpenInstanceRegistry& registry = FSGDTAOpenInstanceRegistry::Get();
    for (const FString& pathKey : pathKeys)
    {
        FText reason;
        TSharedPtr<FSGDTAOpenInstanceHandle> handle = registry.Acquire(pathKey, reason);
        if (!handle.IsValid())
        {
            skippedFiles.Add(FString::Printf(TEXT("%s: %s"), *pathKey, *reason.ToString()));
            continue;
        }

        handles.Add(MoveTemp(handle));
    }

    if (handles.IsEmpty())
    {
        return skippedFiles;
    }

    const TSet<FString> acquiredPaths = GetMatrixPathKeys(handles);
    if (acquiredPaths.IsEmpty())
    {
        for (const TSharedPtr<FSGDTAOpenInstanceHandle>& handle : handles)
        {
            registry.Release(handle);
        }
        return skippedFiles;
    }

    // Compare live paths on open so closing one of two matching windows cannot hide the other.
    for (const TWeakPtr<FSGDTAPropertyMatrixToolkit>& weakMatrix : OPEN_MATRICES)
    {
        const TSharedPtr<FSGDTAPropertyMatrixToolkit> existingMatrix = weakMatrix.Pin();
        if (!existingMatrix.IsValid())
        {
            continue;
        }

        const TSet<FString> existingPaths = GetMatrixPathKeys(existingMatrix->InstanceHandles);
        if (existingPaths.Num() == acquiredPaths.Num() && existingPaths.Includes(acquiredPaths))
        {
            for (const TSharedPtr<FSGDTAOpenInstanceHandle>& handle : handles)
            {
                registry.Release(handle);
            }
            existingMatrix->FocusWindow();
            return skippedFiles;
        }
    }

    TSharedRef<FSGDTAPropertyMatrixToolkit> toolkit = MakeShared<FSGDTAPropertyMatrixToolkit>();
    toolkit->Initialize(handles);
    return skippedFiles;
}

UClass* FSGDTAPropertyMatrixToolkit::ResolveSharedBaseClass(const TArray<UClass*>& Classes)
{
    if (Classes.IsEmpty())
    {
        return USGDynamicTextAsset::StaticClass();
    }

    for (UClass* candidateClass = Classes[0]; candidateClass; candidateClass = candidateClass->GetSuperClass())
    {
        if (candidateClass == UObject::StaticClass())
        {
            break;
        }

        bool bIsSharedBase = true;
        for (int32 classIndex = 1; classIndex < Classes.Num(); ++classIndex)
        {
            UClass* currentClass = Classes[classIndex];
            if (!currentClass)
            {
                bIsSharedBase = false;
                break;
            }

            if (!currentClass->IsChildOf(candidateClass))
            {
                bIsSharedBase = false;
                break;
            }
        }

        if (bIsSharedBase)
        {
            return candidateClass;
        }
    }

    return USGDynamicTextAsset::StaticClass();
}

TArray<FProperty*> FSGDTAPropertyMatrixToolkit::GetDefaultPinnedProperties(
    UClass* PrimaryClass,
    TFunctionRef<bool(const FProperty*)> PropertyPermissionFilter)
{
    TArray<FProperty*> properties;
    if (!PrimaryClass)
    {
        return properties;
    }

    if (!PrimaryClass->IsChildOf(USGDynamicTextAsset::StaticClass()))
    {
        return properties;
    }

    TArray<UClass*> dtaClasses;
    for (UClass* dtaClass = PrimaryClass;
        dtaClass && dtaClass != USGDynamicTextAsset::StaticClass();
        dtaClass = dtaClass->GetSuperClass())
    {
        dtaClasses.Add(dtaClass);
    }

    for (int32 classIndex = dtaClasses.Num() - 1; classIndex >= 0; --classIndex)
    {
        UClass* dtaClass = dtaClasses[classIndex];
        for (TFieldIterator<FProperty> itr(dtaClass, EFieldIteratorFlags::ExcludeSuper); itr; ++itr)
        {
            FProperty* property = *itr;
            if (!IsEditableDTAColumnProperty(property))
            {
                continue;
            }

            if (!PropertyPermissionFilter(property))
            {
                continue;
            }

            properties.Add(property);
        }
    }

    return properties;
}

FName FSGDTAPropertyMatrixToolkit::GetToolkitFName() const
{
    return FName(TEXT("SGDTAPropertyMatrix"));
}

FText FSGDTAPropertyMatrixToolkit::GetBaseToolkitName() const
{
    return INVTEXT("DTA Property Matrix");
}

FText FSGDTAPropertyMatrixToolkit::GetToolkitName() const
{
    TArray<UClass*> classes;
    bool bAnyDirty = false;
    int32 rowCount = 0;
    for (const TSharedPtr<FSGDTAOpenInstanceHandle>& handle : InstanceHandles)
    {
        if (!handle.IsValid())
        {
            continue;
        }

        const TSharedPtr<FSGDTAOpenInstance> instance = handle->GetInstance();
        if (!instance.IsValid())
        {
            continue;
        }

        UObject* object = instance->GetEditedObject();
        if (!IsValid(object))
        {
            continue;
        }

        ++rowCount;
        classes.AddUnique(object->GetClass());
        if (instance->IsDirty())
        {
            bAnyDirty = true;
        }
    }

    const UClass* sharedBaseClass = ResolveSharedBaseClass(classes);
    const FText dirtyMarker = bAnyDirty ? INVTEXT("*") : FText::GetEmpty();
    return FText::Format(
        INVTEXT("{0} {1} DTAs - Property Matrix{2}"),
        FText::AsNumber(rowCount),
        FText::FromString(sharedBaseClass ? sharedBaseClass->GetName() : USGDynamicTextAsset::StaticClass()->GetName()),
        dirtyMarker);
}

FString FSGDTAPropertyMatrixToolkit::GetWorldCentricTabPrefix() const
{
    return TEXT("SGDTAPropertyMatrix");
}

FLinearColor FSGDTAPropertyMatrixToolkit::GetWorldCentricTabColorScale() const
{
    return FLinearColor::White;
}

void FSGDTAPropertyMatrixToolkit::RegisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
{
    FAssetEditorToolkit::RegisterTabSpawners(InTabManager);

    InTabManager->RegisterTabSpawner(
        MATRIX_GRID_TAB_ID,
        FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&)
        {
            FPropertyEditorModule& propertyModule =
                FModuleManager::GetModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
            const TArray<TSharedRef<IPropertyTableCustomColumn>> customColumns = {
                MakeShared<FSGDTAMatrixRowCustomization>(InstanceHandles, ValidationProblemPaths, SaveReasonByPath)
            };
            return SNew(SDockTab)
                .Label(INVTEXT("Grid"))
                .OnPersistVisualState(this, &FSGDTAPropertyMatrixToolkit::ClearHostTabPersist)
                .TabColorScale(GetTabColorScale())
                [
                    SNew(SSGDTAMatrixTabContent)
                    .GetGridCell(PropertyTable.ToSharedRef(), &IPropertyTable::GetCurrentCell)
                    .OnDeselect(this, &FSGDTAPropertyMatrixToolkit::HandleDeselect)
                    [
                        propertyModule.CreatePropertyTableWidget(PropertyTable.ToSharedRef(), customColumns)
                    ]
                ];
        }))
        .SetDisplayName(INVTEXT("Grid"))
        .SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("LevelEditor.Tabs.Viewports")))
        .SetCanSidebarTab(false);

    InTabManager->RegisterTabSpawner(
        MATRIX_PIN_TAB_ID,
        FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&)
        {
            return SNew(SDockTab)
                .Label(INVTEXT("Pinned Columns"))
                .OnPersistVisualState(this, &FSGDTAPropertyMatrixToolkit::ClearHostTabPersist)
                .TabColorScale(GetTabColorScale())
                [
                    SNew(SSGDTAMatrixTabContent)
                    .OnDeselect(this, &FSGDTAPropertyMatrixToolkit::HandleDeselect)
                    [
                        SNew(SBorder)
                        .Padding(4.0f)
                        .BorderImage(FAppStyle::GetBrush(TEXT("ToolPanel.GroupBorder")))
                        [
                            PinTree.ToSharedRef()
                        ]
                    ]
                ];
        }))
        .SetDisplayName(INVTEXT("Pinned Columns"))
        .SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("PropertyEditor.Grid.TabIcon")))
        .SetCanSidebarTab(false);

    InTabManager->RegisterTabSpawner(
        MATRIX_DETAILS_TAB_ID,
        FOnSpawnTab::CreateLambda([this](const FSpawnTabArgs&)
        {
            return SNew(SDockTab)
                .Label(INVTEXT("Details"))
                .OnPersistVisualState(this, &FSGDTAPropertyMatrixToolkit::ClearHostTabPersist)
                [
                    SNew(SSGDTAMatrixTabContent)
                    .OnDeselect(this, &FSGDTAPropertyMatrixToolkit::HandleDeselect)
                    [
                        DetailsView.ToSharedRef()
                    ]
                ];
        }))
        .SetDisplayName(INVTEXT("Details"))
        .SetIcon(FSlateIcon(FAppStyle::GetAppStyleSetName(), TEXT("LevelEditor.Tabs.Details")))
        .SetCanSidebarTab(false);
}

void FSGDTAPropertyMatrixToolkit::UnregisterTabSpawners(const TSharedRef<FTabManager>& InTabManager)
{
    InTabManager->UnregisterTabSpawner(MATRIX_GRID_TAB_ID);
    InTabManager->UnregisterTabSpawner(MATRIX_PIN_TAB_ID);
    InTabManager->UnregisterTabSpawner(MATRIX_DETAILS_TAB_ID);
    FAssetEditorToolkit::UnregisterTabSpawners(InTabManager);
}

bool FSGDTAPropertyMatrixToolkit::IncludeAssetInRestoreOpenAssetsPrompt(UObject* Asset) const
{
    return false;
}

bool FSGDTAPropertyMatrixToolkit::CanSaveAsset() const
{
    return CanSaveAll();
}

void FSGDTAPropertyMatrixToolkit::SaveAsset_Execute()
{
    SaveAll();
}

void FSGDTAPropertyMatrixToolkit::CommitFocusedMatrixEdit(const FSGDTAPropertyMatrixToolkit* ClosingMatrix)
{
    // A window close can arrive before the focused cell or details field loses focus.
    FSlateApplication& slate = FSlateApplication::Get();
    const int32 keyboardUser = slate.GetUserIndexForKeyboard();
    for (const TWeakPtr<FSGDTAPropertyMatrixToolkit>& weakMatrix : OPEN_MATRICES)
    {
        const TSharedPtr<FSGDTAPropertyMatrixToolkit> matrix = weakMatrix.Pin();
        if (!matrix.IsValid())
        {
            continue;
        }
        if (ClosingMatrix && matrix.Get() != ClosingMatrix)
        {
            continue;
        }
        if (!matrix->TabManager.IsValid())
        {
            continue;
        }
        for (const FName& tabId : {MATRIX_GRID_TAB_ID, MATRIX_DETAILS_TAB_ID, MATRIX_PIN_TAB_ID})
        {
            const TSharedPtr<SDockTab> tab = matrix->TabManager->FindExistingLiveTab(tabId);
            if (tab.IsValid() && tab->GetContent()->HasUserFocusedDescendants(keyboardUser))
            {
                slate.ClearKeyboardFocus();
                return;
            }
        }
    }
}

TSharedPtr<SDockTab> FSGDTAPropertyMatrixToolkit::GetMatrixHostTab() const
{
    return TabManager.IsValid() ? TabManager->GetOwnerTab() : nullptr;
}

void FSGDTAPropertyMatrixToolkit::HandleHostTabPersist()
{
    // RequestCloseTab and a floating window's close both persist before checking the tab.
    // A deferred save of just the global layout has no panel callbacks. Expire it before File > Exit.
    HostTabPersistFrame = GFrameCounter;
    if (!HostTabPersistExpiry.IsValid())
    {
        HostTabPersistExpiry = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSPLambda(this, [this](float)
        {
            HostTabPersistFrame = MAX_uint64;
            HostTabPersistExpiry.Reset();
            return false;
        }));
    }
}

void FSGDTAPropertyMatrixToolkit::ClearHostTabPersist()
{
    HostTabPersistFrame = MAX_uint64;
    FTSTicker::RemoveTicker(HostTabPersistExpiry);
    HostTabPersistExpiry.Reset();
}

bool FSGDTAPropertyMatrixToolkit::CloseWindow(EAssetEditorCloseReason InCloseReason)
{
    // The base asks OnRequestClose without persisting the tab and returns true even on a veto.
    if (InCloseReason == EAssetEditorCloseReason::AssetEditorHostClosed)
    {
        if (const TSharedPtr<SDockTab> ownerTab = GetMatrixHostTab())
        {
            return ownerTab->RequestCloseTab();
        }
    }
    return FAssetEditorToolkit::CloseWindow(InCloseReason);
}

bool FSGDTAPropertyMatrixToolkit::OnRequestClose(EAssetEditorCloseReason InCloseReason)
{
    if (!FAssetEditorToolkit::OnRequestClose(InCloseReason))
    {
        return false;
    }
    if (InCloseReason == EAssetEditorCloseReason::AssetEditorHostClosed && HostTabPersistFrame != GFrameCounter)
    {
        // CanCloseManager checks every major tab before the editor-wide save dialog.
        return true;
    }
    if (FApp::IsUnattended())
    {
        return true;
    }
    if (GIsRunningUnattendedScript)
    {
        return true;
    }
    if (IsRunningCommandlet())
    {
        return true;
    }
    if (IsEngineExitRequested())
    {
        return true;
    }
    if (!FSlateApplication::IsInitialized())
    {
        return true;
    }

    switch (InCloseReason)
    {
        case EAssetEditorCloseReason::AssetEditorHostClosed:
        {
            break;
        }
        case EAssetEditorCloseReason::CloseAllAssetEditors:
        case EAssetEditorCloseReason::CloseAllEditorsForAsset:
        case EAssetEditorCloseReason::CloseOtherEditors:
        case EAssetEditorCloseReason::EditorRefreshRequested:
        {
            // Keep the last typed value in the registry before the property change listener is removed.
            CommitFocusedMatrixEdit(this);
            return true;
        }
        // RemoveAssetFromAllEditors, AssetUnloadingOrInvalid, AssetForceDeleted
        default:
        {
            return true;
        }
    }
    if (FSlateApplication::Get().GetActiveModalWindow().IsValid())
    {
        return false;
    }

    TRACE_CPUPROFILER_EVENT_SCOPE(FSGDTAPropertyMatrixToolkit::OnRequestClose);

    ClearHostTabPersist();
    if (ConfirmMatrixClose())
    {
        return true;
    }

    // A floating window persists all tabs first, but stops querying them at the first veto.
    const TSharedPtr<SDockTab> ownerTab = GetMatrixHostTab();
    const TSharedPtr<SWindow> window = ownerTab.IsValid() ? ownerTab->GetParentWindow() : nullptr;
    if (!window.IsValid())
    {
        return false;
    }
    for (const TWeakPtr<FSGDTAPropertyMatrixToolkit>& weakMatrix : OPEN_MATRICES)
    {
        const TSharedPtr<FSGDTAPropertyMatrixToolkit> matrix = weakMatrix.Pin();
        if (!matrix.IsValid())
        {
            continue;
        }
        const TSharedPtr<SDockTab> siblingTab = matrix->GetMatrixHostTab();
        if (siblingTab.IsValid() && siblingTab->GetParentWindow() == window)
        {
            matrix->ClearHostTabPersist();
        }
    }
    return false;
}

bool FSGDTAPropertyMatrixToolkit::ConfirmMatrixClose()
{
    CommitFocusedMatrixEdit(this);
    const TArray<FDirtyRow> rows = GetDirtyRows(false);
    if (rows.IsEmpty())
    {
        return true;
    }

    TArray<FString> userFacingIds;
    userFacingIds.Reserve(rows.Num());
    for (const FDirtyRow& row : rows)
    {
        userFacingIds.Add(GetMatrixUserFacingId(*row.Instance));
    }

    switch (FSGDTABatchDialog::ShowMatrixClosePrompt(userFacingIds))
    {
        case ESGDTAMatrixCloseChoice::SaveAll:
        {
            return SaveRows(rows) && !CanSaveAll();
        }
        case ESGDTAMatrixCloseChoice::Revert:
        {
            return RevertRows(rows, /*bRevertOnClose*/ true) && !CanSaveAll();
        }
        // ESGDTAMatrixCloseChoice::Cancel
        default:
        {
            return false;
        }
    }
}

void FSGDTAPropertyMatrixToolkit::OnClose()
{
    FAssetEditorToolkit::OnClose();
    ReleaseRegistryHolds();
}

bool FSGDTAPropertyMatrixToolkit::MatchesContext(const FTransactionContext& InContext,
    const TArray<TPair<UObject*, FTransactionObjectEvent>>& TransactionObjectContexts) const
{
    PendingUndoRows.Reset();
    PendingUndoRedoOperationId = InContext.OperationId;
    if (bHasReleasedRegistryHolds)
    {
        PendingUndoRedoOperationId.Invalidate();
        return false;
    }

    for (const TPair<UObject*, FTransactionObjectEvent>& transactionObjectContext : TransactionObjectContexts)
    {
        UObject* transactionObject = transactionObjectContext.Key;
        if (!IsValid(transactionObject))
        {
            continue;
        }

        for (const TSharedPtr<FSGDTAOpenInstanceHandle>& handle : InstanceHandles)
        {
            if (!handle.IsValid())
            {
                continue;
            }

            const TSharedPtr<FSGDTAOpenInstance> instance = handle->GetInstance();
            UObject* rowObject = instance.IsValid() ? instance->GetEditedObject() : nullptr;
            if (!IsValid(rowObject))
            {
                continue;
            }

            for (UObject* changedObject = transactionObject; changedObject; changedObject = changedObject->GetOuter())
            {
                if (changedObject == rowObject)
                {
                    PendingUndoRows.Add(TObjectKey<UObject>(rowObject));
                    PendingGridRebinds.Add(TObjectKey<UObject>(rowObject));
                    break;
                }
            }
        }
    }

    if (!PendingUndoRows.IsEmpty())
    {
        return true;
    }

    PendingUndoRedoOperationId.Invalidate();
    return false;
}

void FSGDTAPropertyMatrixToolkit::PostUndo(bool bSuccess)
{
    HandleUndoRedo(bSuccess);
}

void FSGDTAPropertyMatrixToolkit::PostRedo(bool bSuccess)
{
    HandleUndoRedo(bSuccess);
}

void FSGDTAPropertyMatrixToolkit::HandleUndoRedo(bool bSuccess)
{
    if (!bSuccess)
    {
        PendingUndoRows.Reset();
        PendingUndoRedoOperationId.Invalidate();
        return;
    }

    if (bHasReleasedRegistryHolds)
    {
        PendingUndoRows.Reset();
        PendingUndoRedoOperationId.Invalidate();
        return;
    }

    if (!PropertyTable.IsValid())
    {
        PendingUndoRows.Reset();
        PendingUndoRedoOperationId.Invalidate();
        return;
    }

    if (FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        FSGDTAOpenInstanceRegistry& registry = FSGDTAOpenInstanceRegistry::Get();
        // Undo callbacks are global, so dirty only rows identified by the transaction object contexts.
        for (const TSharedPtr<FSGDTAOpenInstanceHandle>& handle : InstanceHandles)
        {
            if (!handle.IsValid())
            {
                continue;
            }

            const TSharedPtr<FSGDTAOpenInstance> instance = handle->GetInstance();
            if (!instance.IsValid())
            {
                continue;
            }

            UObject* object = instance->GetEditedObject();
            if (!IsValid(object))
            {
                continue;
            }

            if (!PendingUndoRows.Contains(TObjectKey<UObject>(object)))
            {
                continue;
            }

            registry.MarkDirtyForUndoRedo(instance, PendingUndoRedoOperationId);
        }
    }
    PendingUndoRows.Reset();
    PendingUndoRedoOperationId.Invalidate();

    PropertyTable->RequestRefresh();
    RefreshResetIndicators();
    RefreshPropertyViews(true);
    UpdateWindowTitle();
}

void FSGDTAPropertyMatrixToolkit::Initialize(const TArray<TSharedPtr<FSGDTAOpenInstanceHandle>>& Handles)
{
    InstanceHandles = Handles;
    OPEN_MATRICES.Add(SharedThis(this));

    FPropertyEditorModule& propertyModule =
        FModuleManager::GetModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
    PropertyTable = propertyModule.CreatePropertyTable();
    PropertyTable->OnSelectionChanged()->AddSP(this, &FSGDTAPropertyMatrixToolkit::HandleSelectionChanged);
    PropertyTable->OnRootPathChanged()->AddSP(this, &FSGDTAPropertyMatrixToolkit::ClearGridSelection);
    PropertyTable->OnRowsChanged()->AddSP(this, &FSGDTAPropertyMatrixToolkit::HandleRowsChanged);
    PropertyTable->OnColumnsChanged()->AddSP(this, &FSGDTAPropertyMatrixToolkit::HandleColumnsChanged);

    PinTree = SNew(SSGDTAPropertyMatrixPinTree)
        .IsPinned(this, &FSGDTAPropertyMatrixToolkit::IsPropertyPinned)
        .OnTogglePin(this, &FSGDTAPropertyMatrixToolkit::TogglePropertyPin);

    FDetailsViewArgs detailsViewArgs;
    detailsViewArgs.NameAreaSettings = FDetailsViewArgs::HideNameArea;
    detailsViewArgs.bAllowSearch = true;
    detailsViewArgs.bHideSelectionTip = true;
    detailsViewArgs.bUpdatesFromSelection = false;
    detailsViewArgs.bShowPropertyMatrixButton = false;
    DetailsView = propertyModule.CreateDetailView(detailsViewArgs);

    if (FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        FSGDTAOpenInstanceRegistry& registry = FSGDTAOpenInstanceRegistry::Get();
        RegistryChangedHandle = registry.OnInstanceChanged().AddSP(
            this, &FSGDTAPropertyMatrixToolkit::HandleRegistryChanged);
        RegistryRenamedHandle = registry.OnInstanceRenamed().AddSP(
            this, &FSGDTAPropertyMatrixToolkit::HandleRegistryRenamed);
        RegistryResetHandle = registry.OnInstancesReset().AddSP(
            this, &FSGDTAPropertyMatrixToolkit::HandleRegistryReset);
    }

    ObjectPropertyChangedHandle = FCoreUObjectDelegates::OnObjectPropertyChanged.AddSP(
        this, &FSGDTAPropertyMatrixToolkit::HandleObjectPropertyChanged);

    SetRowsAndRefreshColumns();

    const TSharedRef<FTabManager::FLayout> defaultLayout =
        FTabManager::NewLayout("SGDTAPropertyMatrix_Layout_v1")
        ->AddArea(
            FTabManager::NewPrimaryArea()
            ->SetOrientation(Orient_Horizontal)
            ->Split(
                FTabManager::NewStack()
                ->SetSizeCoefficient(0.65f)
                ->SetHideTabWell(true)
                ->AddTab(MATRIX_GRID_TAB_ID, ETabState::OpenedTab))
            ->Split(
                FTabManager::NewStack()
                ->SetSizeCoefficient(0.35f)
                ->AddTab(MATRIX_PIN_TAB_ID, ETabState::OpenedTab)
                ->AddTab(MATRIX_DETAILS_TAB_ID, ETabState::OpenedTab)
                ->SetForegroundTab(MATRIX_PIN_TAB_ID)));

    USGDynamicTextAssetEditorProxy* proxy = nullptr;
    for (const TSharedPtr<FSGDTAOpenInstanceHandle>& handle : InstanceHandles)
    {
        if (!handle.IsValid())
        {
            continue;
        }

        const TSharedPtr<FSGDTAOpenInstance> instance = handle->GetInstance();
        UObject* object = instance.IsValid() ? instance->GetEditedObject() : nullptr;
        if (!IsValid(object))
        {
            continue;
        }

        proxy = USGDynamicTextAssetEditorProxy::Create(
            instance->GetPathKey(),
            object->GetClass(),
            FSGDynamicTextAssetTypeId::INVALID_TYPE_ID);
        break;
    }

    if (!IsValid(proxy))
    {
        UE_LOG(LogSGDynamicTextAssetsEditor, Error,
            TEXT("FSGDTAPropertyMatrixToolkit::Initialize: No valid registry object remained for initialization"));
        ReleaseRegistryHolds();
        return;
    }

    FAssetEditorToolkit::InitAssetEditor(
        EToolkitMode::Standalone,
        TSharedPtr<IToolkitHost>(),
        FName(TEXT("SGDTAPropertyMatrixApp")),
        defaultLayout,
        true,
        true,
        proxy);

    if (GEditor)
    {
        if (!bIsRegisteredForUndo)
        {
            GEditor->RegisterForUndo(this);
            bIsRegisteredForUndo = true;
        }
    }

    if (const TSharedPtr<SDockTab> ownerTab = GetMatrixHostTab())
    {
        ownerTab->SetOnPersistVisualState(SDockTab::FOnPersistVisualState::CreateSP(
            this, &FSGDTAPropertyMatrixToolkit::HandleHostTabPersist));
    }

    TSharedPtr<FExtender> toolbarExtender = MakeShared<FExtender>();
    toolbarExtender->AddToolBarExtension(
        "Asset",
        EExtensionHook::After,
        nullptr,
        FToolBarExtensionDelegate::CreateLambda([this](FToolBarBuilder& toolbarBuilder)
        {
            toolbarBuilder.BeginSection("SGDTAMatrixOpen");
            toolbarBuilder.AddToolBarButton(
                FUIAction(
                    FExecuteAction::CreateSP(this, &FSGDTAPropertyMatrixToolkit::OpenSelected),
                    FCanExecuteAction::CreateSP(this, &FSGDTAPropertyMatrixToolkit::CanOpenSelected)),
                NAME_None,
                INVTEXT("Open Selected"),
                INVTEXT("Open each selected row in its own DTA editor, or focus the editor already open for it"),
                FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Edit"));
            toolbarBuilder.EndSection();

            toolbarBuilder.BeginSection("SGDTAMatrixSave");
            toolbarBuilder.AddToolBarButton(
                FUIAction(
                    FExecuteAction::CreateSP(this, &FSGDTAPropertyMatrixToolkit::SaveAll),
                    FCanExecuteAction::CreateSP(this, &FSGDTAPropertyMatrixToolkit::CanSaveAll)),
                NAME_None,
                INVTEXT("Save All"),
                INVTEXT("Save every dirty row"),
                FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Save"));
            toolbarBuilder.AddToolBarButton(
                FUIAction(
                    FExecuteAction::CreateSP(this, &FSGDTAPropertyMatrixToolkit::SaveSelected),
                    FCanExecuteAction::CreateSP(this, &FSGDTAPropertyMatrixToolkit::CanSaveSelected)),
                NAME_None,
                INVTEXT("Save Selected"),
                INVTEXT("Save dirty selected rows"),
                FSlateIcon(FAppStyle::GetAppStyleSetName(), "Icons.Save"));
            toolbarBuilder.AddToolBarButton(
                FUIAction(
                    FExecuteAction::CreateSP(this, &FSGDTAPropertyMatrixToolkit::RevertSelected),
                    FCanExecuteAction::CreateSP(this, &FSGDTAPropertyMatrixToolkit::CanRevertSelected)),
                NAME_None,
                INVTEXT("Revert Selected"),
                INVTEXT("Reload selected dirty rows from disk"),
                FSlateIcon(FRevisionControlStyleManager::GetStyleSetName(), "RevisionControl.Actions.Revert"));
            toolbarBuilder.AddToolBarButton(
                FUIAction(
                    FExecuteAction::CreateSP(this, &FSGDTAPropertyMatrixToolkit::RevertAll),
                    FCanExecuteAction::CreateSP(this, &FSGDTAPropertyMatrixToolkit::CanRevertAll)),
                NAME_None,
                INVTEXT("Revert All"),
                INVTEXT("Reload every dirty row from disk"),
                FSlateIcon(FRevisionControlStyleManager::GetStyleSetName(), "RevisionControl.Actions.Revert"));
            toolbarBuilder.EndSection();
        }));
    AddToolbarExtender(toolbarExtender);
    RegenerateMenusAndToolbars();

    TabManager->TryInvokeTab(MATRIX_GRID_TAB_ID);
    UpdateWindowTitle();
}

void FSGDTAPropertyMatrixToolkit::SetRowsAndRefreshColumns()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(FSGDTAPropertyMatrixToolkit::SetRowsAndRefreshColumns);

    if (!PropertyTable.IsValid())
    {
        return;
    }

    TArray<UObject*> objects;
    TMap<TObjectKey<UObject>, FString> pathKeyByObject;
    TSet<FString> survivingSelectedPathKeys;
    for (const TSharedPtr<FSGDTAOpenInstanceHandle>& handle : InstanceHandles)
    {
        if (!handle.IsValid())
        {
            continue;
        }

        const TSharedPtr<FSGDTAOpenInstance> instance = handle->GetInstance();
        UObject* object = instance.IsValid() ? instance->GetEditedObject() : nullptr;
        if (IsValid(object))
        {
            objects.Add(object);
            const FString pathKey = instance->GetPathKey();
            pathKeyByObject.Add(TObjectKey<UObject>(object), pathKey);
            if (SelectedPathKeys.Contains(pathKey))
            {
                survivingSelectedPathKeys.Add(pathKey);
            }
        }
    }

    // Prune replaced or released objects against the full assignment, not the current breadcrumb.
    for (auto itr = PendingGridRebinds.CreateIterator(); itr; ++itr)
    {
        if (!objects.Contains(itr->ResolveObjectPtr()))
        {
            itr.RemoveCurrent();
        }
    }

    bRefreshRows = false;
    bIsAssigningRows = true;
    ClearGridSelection();
    PropertyTable->SetObjects(objects);
    bIsAssigningRows = false;
    HandleColumnsChanged();

    if (!bHasInitializedDefaultColumns)
    {
        bHasInitializedDefaultColumns = true;
        TArray<UClass*> uniqueClasses;
        TArray<int32> classCounts;
        for (UObject* object : objects)
        {
            UClass* objectClass = object->GetClass();
            const int32 classIndex = uniqueClasses.IndexOfByKey(objectClass);
            if (classIndex == INDEX_NONE)
            {
                uniqueClasses.Add(objectClass);
                classCounts.Add(1);
            }
            else
            {
                ++classCounts[classIndex];
            }
        }

        int32 primaryClassIndex = INDEX_NONE;
        int32 highestClassCount = 0;
        for (int32 classIndex = 0; classIndex < classCounts.Num(); ++classIndex)
        {
            if (classCounts[classIndex] > highestClassCount)
            {
                primaryClassIndex = classIndex;
                highestClassCount = classCounts[classIndex];
            }
        }

        if (primaryClassIndex != INDEX_NONE)
        {
            UClass* primaryClass = uniqueClasses[primaryClassIndex];
            const TArray<FProperty*> defaultProperties = GetDefaultPinnedProperties(
                primaryClass,
                [primaryClass](const FProperty* property)
                {
                    return FPropertyEditorPermissionList::Get().DoesPropertyPassFilter(
                        primaryClass, property->GetFName());
                });

            bIsReapplyingPinnedColumns = true;
            for (FProperty* property : defaultProperties)
            {
                const TSharedRef<FPropertyPath> propertyPath = FPropertyPath::Create(property);
                if (!CanAddColumn(propertyPath))
                {
                    continue;
                }

                PinnedPaths.Add(propertyPath);
                PropertyTable->AddColumn(propertyPath);
            }
            bIsReapplyingPinnedColumns = false;
        }
    }

    RequestVisibleGridRebinds();
    TSet<TSharedRef<IPropertyTableRow>> rowsToSelect;
    for (const TSharedRef<IPropertyTableRow>& row : PropertyTable->GetRows())
    {
        UObject* object = row->GetDataSource()->AsUObject().Get();
        if (!IsValid(object))
        {
            continue;
        }

        const FString* pathKey = pathKeyByObject.Find(TObjectKey<UObject>(object));
        if (!pathKey)
        {
            continue;
        }
        if (!survivingSelectedPathKeys.Contains(*pathKey))
        {
            continue;
        }
        rowsToSelect.Add(row);
    }

    bIsAssigningRows = true;
    PropertyTable->SetSelectedRows(rowsToSelect);
    bIsAssigningRows = false;
    SelectedPathKeys = MoveTemp(survivingSelectedPathKeys);
    RefreshPropertyViews(true);
    UpdateWindowTitle();
}

void FSGDTAPropertyMatrixToolkit::ClearGridSelection()
{
    if (!bIsAssigningRows)
    {
        SelectedPathKeys.Reset();
    }
    PropertyTable->SetLastClickedCell(nullptr);
    PropertyTable->SetSelectedCells({});
}

FReply FSGDTAPropertyMatrixToolkit::HandleDeselect()
{
    if (PropertyTable->GetSelectedRows().IsEmpty())
    {
        return FReply::Unhandled();
    }

    ClearGridSelection();
    return FReply::Handled();
}

void FSGDTAPropertyMatrixToolkit::HandleColumnsChanged()
{
    if (bIsAssigningRows)
    {
        return;
    }

    if (bHasReleasedRegistryHolds)
    {
        return;
    }

    if (bIsReapplyingPinnedColumns)
    {
        return;
    }

    bIsReapplyingPinnedColumns = true;
    EnsureMetadataColumns(*PropertyTable, InstanceHandles);

    // UE rebuilds the frozen headers together, but keeps them when the user removes a column.
    TSharedPtr<IPropertyTableColumn> currentHeader;
    for (const TSharedRef<IPropertyTableColumn>& column : PropertyTable->GetColumns())
    {
        if (column->IsFrozen())
        {
            currentHeader = column;
            break;
        }
    }
    const bool bSameHeader = currentHeader.IsValid() && currentHeader == FrozenHeader.Pin();
    FrozenHeader = currentHeader;

    TArray<TSharedRef<FPropertyPath>> retainedPaths;
    for (const TSharedRef<FPropertyPath>& path : PinnedPaths)
    {
        const TSharedPtr<FPropertyPath> columnPath = GetColumnPath(path);
        if (!IsPropertyAvailable(path))
        {
            if (columnPath.IsValid())
            {
                if (const TSharedPtr<IPropertyTableColumn> column = FindColumn(columnPath.ToSharedRef()))
                {
                    PropertyTable->RemoveColumn(column.ToSharedRef());
                }
            }
            continue;
        }

        if (columnPath.IsValid() && !FindColumn(columnPath.ToSharedRef()).IsValid())
        {
            if (bSameHeader)
            {
                continue;
            }
            if (!CanAddColumn(columnPath.ToSharedRef()))
            {
                continue;
            }
            PropertyTable->AddColumn(columnPath.ToSharedRef());
        }
        retainedPaths.Add(path);
    }
    PinnedPaths = MoveTemp(retainedPaths);
    bIsReapplyingPinnedColumns = false;
}

TSharedPtr<FPropertyPath> FSGDTAPropertyMatrixToolkit::GetColumnPath(const TSharedRef<FPropertyPath>& PropertyPath) const
{
    const TSharedRef<FPropertyPath> root = PropertyTable->GetRootPath();
    if (!root->IsValid())
    {
        return PropertyPath;
    }

    int32 prefixLength = root->GetNumProperties();
    if (PropertyPath->GetNumProperties() <= prefixLength)
    {
        return nullptr;
    }

    for (int32 index = 0; index < prefixLength; ++index)
    {
        if (PropertyPath->GetPropertyInfo(index) != root->GetPropertyInfo(index))
        {
            return nullptr;
        }
    }

    // An array breadcrumb puts the element index in the row, not in the column.
    if (IsArrayBreadcrumb(*root))
    {
        ++prefixLength;
    }

    if (prefixLength == PropertyPath->GetNumProperties())
    {
        return nullptr;
    }
    return PropertyPath->TrimRoot(prefixLength);
}

bool FSGDTAPropertyMatrixToolkit::IsPropertyAvailable(const TSharedRef<FPropertyPath>& PropertyPath) const
{
    if (!IsEditableMatrixPath(PropertyPath))
    {
        return false;
    }

    const FProperty* root = PropertyPath->GetRootProperty().Property.Get();
    for (const TSharedPtr<FSGDTAOpenInstanceHandle>& handle : InstanceHandles)
    {
        if (!handle.IsValid())
        {
            continue;
        }

        const TSharedPtr<FSGDTAOpenInstance> instance = handle->GetInstance();
        UObject* object = instance.IsValid() ? instance->GetEditedObject() : nullptr;
        if (!IsValid(object))
        {
            continue;
        }

        if (object->GetClass()->FindPropertyByName(root->GetFName()) != root)
        {
            continue;
        }

        if (FPropertyEditorPermissionList::Get().DoesPropertyPassFilter(object->GetClass(), root->GetFName()))
        {
            return true;
        }
    }

    return false;
}

TSharedPtr<IPropertyTableColumn> FSGDTAPropertyMatrixToolkit::FindColumn(const TSharedRef<FPropertyPath>& ColumnPath) const
{
    for (const TSharedRef<IPropertyTableColumn>& column : PropertyTable->GetColumns())
    {
        const TSharedPtr<FPropertyPath> path = column->GetDataSource()->AsPropertyPath();
        if (path.IsValid() && FPropertyPath::AreEqual(path.ToSharedRef(), ColumnPath))
        {
            return column;
        }
    }
    return nullptr;
}

bool FSGDTAPropertyMatrixToolkit::CanAddColumn(const TSharedRef<FPropertyPath>& ColumnPath) const
{
    // Slate reserves None for the filler column. The grid reserves its special IDs even when hidden.
    static const TArray<FName> RESERVED_IDS = {
        NAME_None, DIRTY_COLUMN_ID, FORMAT_COLUMN_ID, OBJECT_NAME_COLUMN_ID, ROW_HEADER_COLUMN_ID, TEXT("PropertyName")
    };
    const FName columnId(*ColumnPath->ToString());
    const bool bInUse = PropertyTable->GetColumns().ContainsByPredicate(
        [columnId](const TSharedRef<IPropertyTableColumn>& Column) { return Column->GetId() == columnId; });
    if (!RESERVED_IDS.Contains(columnId) && !bInUse)
    {
        return true;
    }

    FNotificationInfo notification(FText::Format(
        INVTEXT("Cannot pin {0}. This column name is reserved or already in use."), FText::FromName(columnId)));
    notification.Image = FAppStyle::GetBrush(TEXT("Icons.WarningWithColor"));
    FSlateNotificationManager::Get().AddNotification(notification);
    return false;
}

bool FSGDTAPropertyMatrixToolkit::IsPropertyPinned(const TSharedRef<FPropertyPath>& PropertyPath) const
{
    const TSharedPtr<FPropertyPath> columnPath = GetColumnPath(PropertyPath);
    return columnPath.IsValid() && FindColumn(columnPath.ToSharedRef()).IsValid();
}

void FSGDTAPropertyMatrixToolkit::TogglePropertyPin(const TSharedRef<FPropertyPath>& PropertyPath)
{
    if (bHasReleasedRegistryHolds)
    {
        return;
    }

    if (!IsPropertyAvailable(PropertyPath))
    {
        return;
    }

    const TSharedPtr<FPropertyPath> columnPath = GetColumnPath(PropertyPath);
    if (!columnPath.IsValid())
    {
        return;
    }

    if (const TSharedPtr<IPropertyTableColumn> column = FindColumn(columnPath.ToSharedRef()))
    {
        PropertyTable->RemoveColumn(column.ToSharedRef());
        return;
    }

    if (!CanAddColumn(columnPath.ToSharedRef()))
    {
        return;
    }

    PinnedPaths.Add(PropertyPath);
    PropertyTable->AddColumn(columnPath.ToSharedRef());
}

void FSGDTAPropertyMatrixToolkit::HandleSelectionChanged()
{
    if (!bIsAssigningRows)
    {
        SelectedPathKeys.Reset();

        TArray<TWeakObjectPtr<UObject>> selection;
        PropertyTable->GetSelectedTableObjects(selection);
        TSet<UObject*> selectedObjects;
        for (const TWeakObjectPtr<UObject>& object : selection)
        {
            UObject* selectedObject = object.Get();
            if (IsValid(selectedObject))
            {
                selectedObjects.Add(selectedObject);
            }
        }

        for (const TSharedPtr<FSGDTAOpenInstanceHandle>& handle : InstanceHandles)
        {
            const TSharedPtr<FSGDTAOpenInstance> instance = handle.IsValid() ? handle->GetInstance() : nullptr;
            UObject* object = instance.IsValid() ? instance->GetEditedObject() : nullptr;
            if (!IsValid(object))
            {
                continue;
            }
            if (selectedObjects.Contains(object))
            {
                SelectedPathKeys.Add(instance->GetPathKey());
            }
        }
    }

    RefreshPropertyViews(false);
}

void FSGDTAPropertyMatrixToolkit::RefreshPropertyViews(bool bForceRefresh)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(FSGDTAPropertyMatrixToolkit::RefreshPropertyViews);

    if (bIsAssigningRows)
    {
        return;
    }

    if (bHasReleasedRegistryHolds)
    {
        return;
    }

    TArray<TWeakObjectPtr<UObject>> selection;
    PropertyTable->GetSelectedTableObjects(selection);
    TSet<UObject*> selectedRows;
    for (const TWeakObjectPtr<UObject>& object : selection)
    {
        selectedRows.Add(object.Get());
    }

    // RemoveRow can leave a removed object in the table's source list. Only target live acquisitions.
    TArray<UObject*> allObjects;
    TArray<UObject*> selectedObjects;
    for (const TSharedPtr<FSGDTAOpenInstanceHandle>& handle : InstanceHandles)
    {
        const TSharedPtr<FSGDTAOpenInstance> instance = handle.IsValid() ? handle->GetInstance() : nullptr;
        UObject* object = instance.IsValid() ? instance->GetEditedObject() : nullptr;
        if (!IsValid(object))
        {
            continue;
        }

        allObjects.Add(object);
        if (selectedRows.Contains(object))
        {
            selectedObjects.Add(object);
        }
    }

    const TArray<UObject*>& targets = selectedObjects.IsEmpty() ? allObjects : selectedObjects;
    PinTree->SetObjects(targets, bForceRefresh);
    TSharedRef<FPropertyPath> root = PropertyTable->GetRootPath();
    const TSet<TSharedRef<IPropertyTableRow>>& rows = PropertyTable->GetSelectedRows();
    if (rows.Num() == 1)
    {
        const TSharedRef<FPropertyPath> partialPath = (*rows.CreateConstIterator())->GetPartialPath();
        if (partialPath->IsValid())
        {
            root = root->ExtendPath(partialPath);
        }
    }
    PinTree->SetRootPath(root);
    DetailsView->SetObjects(targets, true, bForceRefresh);
}

void FSGDTAPropertyMatrixToolkit::HandleRowsChanged()
{
    if (bIsAssigningRows)
    {
        return;
    }

    if (bHasReleasedRegistryHolds)
    {
        return;
    }

    RequestVisibleGridRebinds();

    // A nested grid can omit objects that lack the property or have an empty array.
    if (PropertyTable->GetRootPath()->IsValid())
    {
        HandleSelectionChanged();
        return;
    }

    // UE resets the headers before announcing replacement rows. This is not a user removal.
    if (PropertyTable->GetColumns().IsEmpty())
    {
        return;
    }

    TSet<UObject*> rowObjects;
    for (const TSharedRef<IPropertyTableRow>& row : PropertyTable->GetRows())
    {
        const TWeakObjectPtr<UObject> weakObject = row->GetDataSource()->AsUObject();
        UObject* object = weakObject.Get();
        if (IsValid(object))
        {
            rowObjects.Add(object);
        }
    }

    const int32 previousCount = InstanceHandles.Num();
    for (int32 handleIndex = previousCount - 1; handleIndex >= 0; --handleIndex)
    {
        const TSharedPtr<FSGDTAOpenInstanceHandle>& handle = InstanceHandles[handleIndex];
        const TSharedPtr<FSGDTAOpenInstance> instance = handle.IsValid() ? handle->GetInstance() : nullptr;
        UObject* object = instance.IsValid() ? instance->GetEditedObject() : nullptr;
        if (IsValid(object))
        {
            if (rowObjects.Contains(object))
            {
                continue;
            }
            PendingGridRebinds.Remove(object);
        }
        if (instance.IsValid())
        {
            SelectedPathKeys.Remove(instance->GetPathKey());
        }

        if (FSGDTAOpenInstanceRegistry::IsAvailable())
        {
            FSGDTAOpenInstanceRegistry::Get().Release(handle);
        }
        InstanceHandles.RemoveAt(handleIndex);
    }

    if (InstanceHandles.Num() != previousCount)
    {
        // RemoveRow broadcasts before it finishes removing cells and reconciling selection.
        bRefreshRows = true;
        RequestDeferredRefresh();
    }
    else
    {
        HandleSelectionChanged();
    }
}

void FSGDTAPropertyMatrixToolkit::HandleObjectPropertyChanged(UObject* Object, FPropertyChangedEvent& Event)
{
    if (!IsValid(Object))
    {
        return;
    }

    for (const TSharedPtr<FSGDTAOpenInstanceHandle>& handle : InstanceHandles)
    {
        if (!handle.IsValid())
        {
            continue;
        }

        const TSharedPtr<FSGDTAOpenInstance> instance = handle->GetInstance();
        if (!instance.IsValid())
        {
            continue;
        }

        UObject* rowObject = instance->GetEditedObject();
        bool bObjectBelongsToRow = false;
        for (UObject* changedObject = Object; changedObject; changedObject = changedObject->GetOuter())
        {
            if (changedObject == rowObject)
            {
                bObjectBelongsToRow = true;
                break;
            }
        }

        if (!bObjectBelongsToRow)
        {
            continue;
        }

        SetValidationProblemForPath(instance->GetPathKey(), false);
        SaveReasonByPath->Remove(instance->GetPathKey());

        if (ShouldRefreshResetIndicators(Event))
        {
            PendingGridRebinds.Add(rowObject);
        }

        if (!GIsTransacting && FSGDTAOpenInstanceRegistry::IsAvailable())
        {
            FSGDTAOpenInstanceRegistry::Get().MarkDirty(instance);
        }

        if ((Event.ChangeType & EPropertyChangeType::Interactive) == 0)
        {
            RequestDeferredRefresh();
        }
        UpdateWindowTitle();
        return;
    }
}

void FSGDTAPropertyMatrixToolkit::RequestDeferredRefresh()
{
    if (bHasReleasedRegistryHolds)
    {
        return;
    }
    if (!DeferredRefreshHandle.IsValid())
    {
        DeferredRefreshHandle = FCoreDelegates::OnEndFrame.AddSP(this, &FSGDTAPropertyMatrixToolkit::HandleDeferredRefresh);
    }
}

void FSGDTAPropertyMatrixToolkit::HandleDeferredRefresh()
{
    FCoreDelegates::OnEndFrame.Remove(DeferredRefreshHandle);
    DeferredRefreshHandle.Reset();
    if (!PendingGridRebinds.IsEmpty())
    {
        RefreshResetIndicators();
    }
    if (bRefreshRows)
    {
        SetRowsAndRefreshColumns();
        if (InstanceHandles.IsEmpty())
        {
            if (const TSharedPtr<SDockTab> ownerTab = GetMatrixHostTab())
            {
                ownerTab->RequestCloseTab();
            }
        }
        return;
    }

    // InvalidateCachedState updates editability but not UE's cached multi-object comparisons.
    PinTree->RefreshValues();
    if (DetailsView->GetSelectedObjects().Num() > 1)
    {
        DetailsView->ForceRefresh();
    }
    else
    {
        DetailsView->InvalidateCachedState();
    }
}

void FSGDTAPropertyMatrixToolkit::RequestVisibleGridRebinds()
{
    if (PendingGridRebinds.IsEmpty())
    {
        return;
    }

    for (const TSharedRef<IPropertyTableRow>& row : PropertyTable->GetRows())
    {
        if (PendingGridRebinds.Contains(row->GetDataSource()->AsUObject().Get()))
        {
            // Breadcrumb navigation updates the headers after broadcasting the row change.
            RequestDeferredRefresh();
            return;
        }
    }
}

void FSGDTAPropertyMatrixToolkit::RefreshResetIndicators()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(FSGDTAPropertyMatrixToolkit::RefreshResetIndicators);

    // Queue index discovery for the grid's normal tick, even if an empty array has no row to check.
    if (IsArrayBreadcrumb(*PropertyTable->GetRootPath()))
    {
        PropertyTable->RequestRefresh();
    }

    TArray<TSharedRef<IPropertyTableRow>> affectedRows;
    for (const TSharedRef<IPropertyTableRow>& row : PropertyTable->GetRows())
    {
        if (PendingGridRebinds.Contains(row->GetDataSource()->AsUObject().Get()))
        {
            affectedRows.Add(row);
        }
    }
    if (affectedRows.IsEmpty())
    {
        return;
    }

    // Collect every index for an object before consuming its key. Hidden objects wait for a row change.
    for (const TSharedRef<IPropertyTableRow>& row : affectedRows)
    {
        PendingGridRebinds.Remove(row->GetDataSource()->AsUObject().Get());
    }

    // Native cells hold weak coordinates. Capture them while the table still owns the selection.
    struct FCellLocation
    {
        TSharedRef<IPropertyTableRow> Row;
        TSharedRef<IPropertyTableColumn> Column;
    };
    TMap<TSharedPtr<IPropertyTableCell>, FCellLocation> selection;
    for (const TSharedRef<IPropertyTableCell>& cell : PropertyTable->GetSelectedCells())
    {
        selection.Add(cell, FCellLocation{cell->GetRow(), cell->GetColumn()});
    }
    TArray<TSharedRef<IPropertyTableRow>> originalRows = PropertyTable->GetRows();
    const TSet<TSharedRef<IPropertyTableRow>> selectedRows = PropertyTable->GetSelectedRows();
    const TSharedPtr<IPropertyTableCell> current = PropertyTable->GetCurrentCell();
    const TSharedPtr<IPropertyTableCell> clicked = PropertyTable->GetLastClickedCell();
    const TSharedPtr<IPropertyTableCell> first = PropertyTable->GetFirstCellInSelection();
    const TSharedPtr<IPropertyTableCell> last = PropertyTable->GetLastCellInSelection();

    // RequestRefresh and SetObjects both reuse cached nodes. RemoveRow drops them and their cells.
    // Suppress our removal handler so the registry keeps the same objects and unsaved edits.
    bIsAssigningRows = true;
    PropertyTable->SetLastClickedCell(nullptr);
    for (const TSharedRef<IPropertyTableRow>& row : affectedRows)
    {
        PropertyTable->RemoveRow(row);
    }

    if (bRefreshRows)
    {
        bIsAssigningRows = false;
        return;
    }

    for (const TSharedRef<IPropertyTableRow>& row : affectedRows)
    {
        PropertyTable->AddRow(row);
    }
    // AddRow appends. Restore the order before validation so rejected rows stay removed.
    PropertyTable->GetRows() = MoveTemp(originalRows);

    for (const TSharedRef<IPropertyTableRow>& row : affectedRows)
    {
        if (row->GetPartialPath()->IsValid())
        {
            // With a fresh object node, UE removes a missing index before trying to read its value.
            row->Tick();
        }
    }

    // A rejected index evicts the shared node again. Finish validation before rebinding any siblings.
    const TSet<TSharedRef<IPropertyTableRow>> liveRows(PropertyTable->GetRows());
    for (const TSharedRef<IPropertyTableRow>& row : affectedRows)
    {
        if (liveRows.Contains(row))
        {
            row->Refresh();
        }
    }

    // Last-click and range anchors can outlive their weak row or column. Only remap selected cells
    // whose coordinates still belong to the table. UE's SelectCellRange assumes both indices exist.
    const auto resolveCell = [this, &selection, &liveRows](const TSharedPtr<IPropertyTableCell>& Cell)
        -> TSharedPtr<IPropertyTableCell>
    {
        const FCellLocation* location = selection.Find(Cell);
        if (!location)
        {
            return nullptr;
        }
        if (!liveRows.Contains(location->Row))
        {
            return nullptr;
        }
        if (!PropertyTable->GetColumns().Contains(location->Column))
        {
            return nullptr;
        }
        return location->Column->GetCell(location->Row);
    };

    TSet<TSharedRef<IPropertyTableCell>> restored;
    for (const auto& entry : selection)
    {
        if (const TSharedPtr<IPropertyTableCell> rebound = resolveCell(entry.Key))
        {
            restored.Add(rebound.ToSharedRef());
        }
    }
    const TSet<TSharedRef<IPropertyTableCell>>& selectedCells = PropertyTable->GetSelectedCells();
    if (selectedCells.Num() != restored.Num())
    {
        const TSharedPtr<IPropertyTableCell> start = resolveCell(first);
        const TSharedPtr<IPropertyTableCell> end = resolveCell(last);
        if (start.IsValid() && end.IsValid())
        {
            PropertyTable->SelectCellRange(start.ToSharedRef(), end.ToSharedRef());
        }
    }
    // Ctrl-click selections and ranges split by sorting cannot be represented by two endpoints.
    const bool bSelectionMatches = selectedCells.Num() == restored.Num() && selectedCells.Includes(restored);
    if (!bSelectionMatches)
    {
        PropertyTable->SetSelectedCells(restored);
    }
    const TSet<TSharedRef<IPropertyTableRow>> restoredRows = selectedRows.Intersect(liveRows);
    const TSet<TSharedRef<IPropertyTableRow>>& tableRows = PropertyTable->GetSelectedRows();
    const bool bRowsMatch = tableRows.Num() == restoredRows.Num() && tableRows.Includes(restoredRows);
    if (!bRowsMatch)
    {
        PropertyTable->SetSelectedRows(restoredRows);
    }
    if (const TSharedPtr<IPropertyTableCell> focus = resolveCell(current))
    {
        PropertyTable->SetCurrentCell(focus);
    }
    PropertyTable->SetLastClickedCell(resolveCell(clicked));
    bIsAssigningRows = false;
    if (restoredRows.Num() != selectedRows.Num())
    {
        RefreshPropertyViews(false);
    }
}

void FSGDTAPropertyMatrixToolkit::UpdateWindowTitle()
{
    if (const TSharedPtr<SDockTab> ownerTab = GetMatrixHostTab())
    {
        ownerTab->SetLabel(GetToolkitName());
    }
}

void FSGDTAPropertyMatrixToolkit::OpenSelected()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(FSGDTAPropertyMatrixToolkit::OpenSelected);

    if (!PropertyTable.IsValid())
    {
        return;
    }

    const TArray<TSharedRef<FSGDTAOpenInstance>> selectedInstances =
        GetSelectedMatrixInstances(*PropertyTable, InstanceHandles);
    if (selectedInstances.IsEmpty())
    {
        return;
    }

    // Toolbar buttons do not take focus, so commit a value still being typed before an editor shows it.
    CommitFocusedMatrixEdit(this);

    if (selectedInstances.Num() > FSGDynamicTextAssetEditorConstants::BULK_OPEN_WARNING_THRESHOLD)
    {
        const FText message = FText::Format(
            INVTEXT("Open {0} dynamic text assets? This will open {0} editor tabs."),
            FText::AsNumber(selectedInstances.Num()));

        const EAppReturnType::Type result = FMessageDialog::Open(
            EAppMsgType::OkCancel,
            message,
            INVTEXT("Open Multiple Dynamic Text Assets"));

        if (result != EAppReturnType::Ok)
        {
            return;
        }
    }

    const USGDynamicTextAssetRegistry* typeRegistry = USGDynamicTextAssetRegistry::Get();
    int32 requestedCount = 0;
    for (const TSharedRef<FSGDTAOpenInstance>& instance : selectedInstances)
    {
        UObject* object = instance->GetEditedObject();
        if (!IsValid(object))
        {
            UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
                TEXT("FSGDTAPropertyMatrixToolkit::OpenSelected: Skipped FilePath(%s) because the registry no longer holds its object"),
                *instance->GetPathKey());
            continue;
        }

        // The live path key follows a rename or format conversion, and the live class follows a class
        // replacement, so no disk read is needed.
        UClass* objectClass = object->GetClass();
        const FSGDynamicTextAssetTypeId typeId = typeRegistry
            ? typeRegistry->GetTypeIdForClass(objectClass)
            : FSGDynamicTextAssetTypeId::INVALID_TYPE_ID;
        FSGDynamicTextAssetEditorToolkit::OpenEditor(instance->GetPathKey(), objectClass, typeId);
        ++requestedCount;
    }

    UE_LOG(LogSGDynamicTextAssetsEditor, Log,
        TEXT("FSGDTAPropertyMatrixToolkit::OpenSelected: Requested RequestedCount(%d) of SelectedCount(%d) dynamic text asset editor(s)"),
        requestedCount, selectedInstances.Num());
}

bool FSGDTAPropertyMatrixToolkit::CanOpenSelected() const
{
    if (!PropertyTable.IsValid())
    {
        return false;
    }
    const TSet<TObjectKey<UObject>> selectedObjects = GetSelectedMatrixObjects(PropertyTable->GetSelectedRows());
    if (selectedObjects.IsEmpty())
    {
        return false;
    }
    return InstanceHandles.ContainsByPredicate([&selectedObjects](const TSharedPtr<FSGDTAOpenInstanceHandle>& Handle)
    {
        const TSharedPtr<FSGDTAOpenInstance> instance = Handle.IsValid() ? Handle->GetInstance() : nullptr;
        return instance.IsValid() && selectedObjects.Contains(TObjectKey<UObject>(instance->GetEditedObject()));
    });
}

bool FSGDTAPropertyMatrixToolkit::CanSaveAll() const
{
    if (!PropertyTable.IsValid())
    {
        return false;
    }
    return InstanceHandles.ContainsByPredicate([](const TSharedPtr<FSGDTAOpenInstanceHandle>& Handle)
    {
        return GetDirtyMatrixInstance(Handle).IsValid();
    });
}

bool FSGDTAPropertyMatrixToolkit::CanSaveSelected() const
{
    if (!PropertyTable.IsValid())
    {
        return false;
    }
    const TSet<TObjectKey<UObject>> selectedObjects = GetSelectedMatrixObjects(PropertyTable->GetSelectedRows());
    if (selectedObjects.IsEmpty())
    {
        return false;
    }
    return InstanceHandles.ContainsByPredicate([&selectedObjects](const TSharedPtr<FSGDTAOpenInstanceHandle>& Handle)
    {
        const TSharedPtr<FSGDTAOpenInstance> instance = GetDirtyMatrixInstance(Handle);
        return instance.IsValid() && selectedObjects.Contains(TObjectKey<UObject>(instance->GetEditedObject()));
    });
}

bool FSGDTAPropertyMatrixToolkit::CanRevertSelected() const
{
    return CanSaveSelected();
}

bool FSGDTAPropertyMatrixToolkit::CanRevertAll() const
{
    return CanSaveAll();
}

TArray<FSGDTAPropertyMatrixToolkit::FDirtyRow> FSGDTAPropertyMatrixToolkit::GetDirtyRows(bool bSelectedOnly) const
{
    TArray<FDirtyRow> dirtyRows;
    if (!PropertyTable.IsValid())
    {
        return dirtyRows;
    }

    TSet<TObjectKey<UObject>> selectedObjects;
    if (bSelectedOnly)
    {
        selectedObjects = GetSelectedMatrixObjects(PropertyTable->GetSelectedRows());
    }

    TMap<TObjectKey<UObject>, TSharedPtr<FSGDTAOpenInstance>> pending;
    for (const TSharedPtr<FSGDTAOpenInstanceHandle>& handle : InstanceHandles)
    {
        const TSharedPtr<FSGDTAOpenInstance> instance = GetDirtyMatrixInstance(handle);
        if (!instance.IsValid())
        {
            continue;
        }
        const TObjectKey<UObject> objectKey(instance->GetEditedObject());
        if (bSelectedOnly && !selectedObjects.Contains(objectKey))
        {
            continue;
        }
        pending.Add(objectKey, instance);
    }

    // A breadcrumb can show several array elements belonging to the same object.
    dirtyRows.Reserve(pending.Num());
    const auto appendDirtyObject = [&pending, &dirtyRows](UObject* Object)
    {
        TSharedPtr<FSGDTAOpenInstance> instance;
        if (IsValid(Object) && pending.RemoveAndCopyValue(TObjectKey<UObject>(Object), instance))
        {
            dirtyRows.Emplace(instance.ToSharedRef());
        }
    };

    for (const TSharedRef<IPropertyTableRow>& row : PropertyTable->GetRows())
    {
        appendDirtyObject(row->GetDataSource()->AsUObject().Get());
    }

    // Include rows temporarily hidden by property breadcrumbs, preserving the original handle order.
    for (const TSharedPtr<FSGDTAOpenInstanceHandle>& handle : InstanceHandles)
    {
        if (pending.IsEmpty())
        {
            break;
        }
        const TSharedPtr<FSGDTAOpenInstance> instance = handle.IsValid() ? handle->GetInstance() : nullptr;
        appendDirtyObject(instance.IsValid() ? instance->GetEditedObject() : nullptr);
    }
    return dirtyRows;
}

void FSGDTAPropertyMatrixToolkit::SaveAll()
{
    SaveRows(GetDirtyRows(false));
}

void FSGDTAPropertyMatrixToolkit::SaveSelected()
{
    SaveRows(GetDirtyRows(true));
}

bool FSGDTAPropertyMatrixToolkit::SaveRows(const TArray<FDirtyRow>& Rows)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(FSGDTAPropertyMatrixToolkit::SaveRows);

    if (Rows.IsEmpty())
    {
        return true;
    }
    if (!FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        return false;
    }

    enum class EBatchSaveOutcome : uint8
    {
        Pending,
        Skipped,
        Failed,
        Saved
    };

    struct FBatchSaveItem
    {
        FText Reason = FText::GetEmpty();
        EBatchSaveOutcome Outcome = EBatchSaveOutcome::Pending;
    };

    // Keep the decision indices in grid order without copying the serialized snapshots.
    TArray<FSGDTAPreparedWrite> preparedWrites;
    preparedWrites.Reserve(Rows.Num());
    TArray<FBatchSaveItem> items;
    items.SetNum(Rows.Num());
    TArray<FString> reportLines;
    bool bHasWarnings = false;
    FSGDTAWritePolicy preparePolicy;
    for (const FDirtyRow& row : Rows)
    {
        if (!row.IsCurrent())
        {
            UE_LOG(LogSGDynamicTextAssetsEditor, Warning,
                TEXT("FSGDTAPropertyMatrixToolkit::SaveRows: Cancelled save because the edit changed for FilePath(%s)"),
                *row.PathKey);
            RefreshSaveState();
            return false;
        }
        const TSharedRef<FSGDTAOpenInstance>& instance = row.Instance;
        const FString& pathKey = row.PathKey;
        SaveReasonByPath->Remove(pathKey);

        const TStrongObjectPtr<UObject> object(instance->GetEditedObject());
        const FSGDynamicTextAssetVersion formatVersion = instance->GetLoadedFileFormatVersion();
        FSGDTAPreparedWrite& prepared = preparedWrites.Add_GetRef(FSGDynamicTextAssetWritePipeline::Prepare(
            pathKey, object.Get(), formatVersion, preparePolicy, EDataValidationUsecase::Save));
        prepared.PreparedRevision = row.Revision;

        bool bHasValidationProblem = prepared.Validation.HasErrors();
        if (prepared.HasWarnings())
        {
            bHasWarnings = true;
            bHasValidationProblem = true;
        }
        if (row.IsCurrent())
        {
            SetValidationProblemForPath(pathKey, bHasValidationProblem);
        }

        FString section;
        if (!prepared.IsReady() && !prepared.Validation.HasErrors())
        {
            const FText reason = prepared.Reason.IsEmpty() ? INVTEXT("The file could not be prepared for saving.") : prepared.Reason;
            section = FString::Printf(TEXT("  Error: %s\n"), *reason.ToString());
        }
        if (bHasValidationProblem)
        {
            section += prepared.Validation.ToFormattedString();
        }
        if (!section.IsEmpty())
        {
            reportLines.Add(GetDisplayFilePath(pathKey) + TEXT("\n") + section.TrimEnd());
        }
    }

    ESGDTABatchValidationChoice validationChoice = ESGDTABatchValidationChoice::SaveAll;
    if (!reportLines.IsEmpty())
    {
        const FText report = FText::FromString(FString::Join(reportLines, TEXT("\n\n")));
        validationChoice = FSGDTABatchDialog::ShowValidationReport(report, bHasWarnings);
    }

    ESGDTABatchValidationAction validationAction = ESGDTABatchValidationAction::SaveAll;
    if (validationChoice == ESGDTABatchValidationChoice::SaveWithoutWarnedFiles)
    {
        validationAction = ESGDTABatchValidationAction::SaveWithoutWarnedFiles;
    }
    else if (validationChoice == ESGDTABatchValidationChoice::SaveRemainingFiles)
    {
        validationAction = ESGDTABatchValidationAction::SaveRemainingFiles;
    }
    else if (validationChoice == ESGDTABatchValidationChoice::Cancel)
    {
        validationAction = ESGDTABatchValidationAction::Cancel;
    }
    const FSGDTABatchWriteDecision validationDecision =
        FSGDynamicTextAssetWritePipeline::SelectBatchWrites(preparedWrites, validationAction);
    for (const TPair<int32, FText>& pair : validationDecision.SkippedReasons)
    {
        FBatchSaveItem& item = items[pair.Key];
        item.Outcome = EBatchSaveOutcome::Skipped;
        item.Reason = pair.Value;
        const FSGDTAPreparedWrite& prepared = preparedWrites[pair.Key];
        if (validationDecision.bCancelled && Rows[pair.Key].IsCurrent())
        {
            SaveReasonByPath->Add(prepared.FilePath, item.Reason);
        }
    }
    for (const TPair<int32, FText>& pair : validationDecision.FailedReasons)
    {
        FBatchSaveItem& item = items[pair.Key];
        item.Outcome = EBatchSaveOutcome::Failed;
        item.Reason = pair.Value;
    }
    if (validationDecision.bCancelled)
    {
        RefreshSaveState();
        return false;
    }

    // A newer edit can coexist with a prepared snapshot, but a moved or reverted target cannot.
    const auto canWriteSnapshot = [&Rows, &items](int32 ItemIndex)
    {
        if (Rows[ItemIndex].IsPending())
        {
            return true;
        }
        items[ItemIndex].Outcome = EBatchSaveOutcome::Skipped;
        items[ItemIndex].Reason = INVTEXT("The original edit is no longer pending at this path.");
        return false;
    };

    TMap<FString, int32> checkoutIndexByPath;
    TArray<FString> checkoutPaths;
    for (const int32 itemIndex : validationDecision.EligibleIndices)
    {
        if (!canWriteSnapshot(itemIndex))
        {
            continue;
        }
        const FString& path = preparedWrites[itemIndex].FilePath;
        FString otherUser;
        if (!FSGDynamicTextAssetWritePipeline::RunSourceControlPreflight(path, otherUser))
        {
            FBatchSaveItem& item = items[itemIndex];
            item.Outcome = EBatchSaveOutcome::Skipped;
            item.Reason = FText::Format(INVTEXT("The file is checked out by {0}."), FText::FromString(otherUser));
            continue;
        }
        checkoutIndexByPath.Add(path, itemIndex);
        checkoutPaths.Add(path);
    }

    TArray<FSGDTASourceControlFileFailure> checkoutFailures;
    FSGDynamicTextAssetSourceControl::CheckOutFiles(checkoutPaths, checkoutFailures);
    for (const FSGDTASourceControlFileFailure& failure : checkoutFailures)
    {
        FBatchSaveItem& item = items[checkoutIndexByPath.FindChecked(failure.FilePath)];
        item.Outcome = failure.bCheckedOutByOther ? EBatchSaveOutcome::Skipped : EBatchSaveOutcome::Failed;
        item.Reason = failure.Reason;
    }

    TSet<int32> readOnlyIndices;
    TArray<int32> readOnlyCandidates;
    TArray<FString> readOnlyPaths;
    for (const int32 itemIndex : validationDecision.EligibleIndices)
    {
        if (items[itemIndex].Outcome != EBatchSaveOutcome::Pending)
        {
            continue;
        }
        readOnlyCandidates.Add(itemIndex);
        const FString& path = preparedWrites[itemIndex].FilePath;
        const ESGDTAWritePermission permission = FSGDynamicTextAssetWritePipeline::QueryWritePermission(path);
        if (permission == ESGDTAWritePermission::ReadOnlyOnDisk)
        {
            readOnlyIndices.Add(itemIndex);
            readOnlyPaths.Add(path);
        }
    }

    ESGDTAReadOnlyChoice readOnlyChoice = ESGDTAReadOnlyChoice::MakeWritable;
    TArray<FString> makeWritablePaths;
    if (!readOnlyPaths.IsEmpty())
    {
        readOnlyChoice = FSGDTABatchDialog::ShowReadOnlyFiles(readOnlyPaths, makeWritablePaths);
    }

    TSet<int32> makeWritableIndices;
    for (const FString& path : makeWritablePaths)
    {
        makeWritableIndices.Add(checkoutIndexByPath.FindChecked(path));
    }
    ESGDTABatchReadOnlyAction readOnlyAction = ESGDTABatchReadOnlyAction::MakeWritable;
    if (readOnlyChoice == ESGDTAReadOnlyChoice::Skip)
    {
        readOnlyAction = ESGDTABatchReadOnlyAction::Skip;
    }
    else if (readOnlyChoice == ESGDTAReadOnlyChoice::Cancel)
    {
        readOnlyAction = ESGDTABatchReadOnlyAction::Cancel;
    }
    const FSGDTABatchReadOnlyDecision readOnlyDecision =
        FSGDynamicTextAssetWritePipeline::ResolveReadOnlyBatch(
            readOnlyCandidates, readOnlyIndices, makeWritableIndices, readOnlyAction);
    for (const TPair<int32, FText>& pair : readOnlyDecision.SkippedReasons)
    {
        FBatchSaveItem& item = items[pair.Key];
        item.Outcome = EBatchSaveOutcome::Skipped;
        item.Reason = pair.Value;
    }
    TArray<int32> writableIndices;
    for (const int32 itemIndex : readOnlyDecision.EligibleIndices)
    {
        if (!readOnlyIndices.Contains(itemIndex))
        {
            writableIndices.Add(itemIndex);
            continue;
        }
        if (!canWriteSnapshot(itemIndex))
        {
            continue;
        }

        FBatchSaveItem& item = items[itemIndex];
        IPlatformFile& platformFile = FPlatformFileManager::Get().GetPlatformFile();
        if (!platformFile.SetReadOnly(*preparedWrites[itemIndex].FilePath, false))
        {
            item.Outcome = EBatchSaveOutcome::Failed;
            item.Reason = INVTEXT("The file could not be made writable.");
            continue;
        }
        writableIndices.Add(itemIndex);
    }

    FSGDTAWritePolicy commitPolicy;
    commitPolicy.bRepeatIdentityGuard = true;
    commitPolicy.bRunSourceControlPreflight = false;
    commitPolicy.bAutoCheckOut = false;
    for (const int32 itemIndex : writableIndices)
    {
        if (!canWriteSnapshot(itemIndex))
        {
            continue;
        }
        FBatchSaveItem& item = items[itemIndex];
        const FDirtyRow& row = Rows[itemIndex];
        const FSGDTAPreparedWrite& prepared = preparedWrites[itemIndex];
        const FSGDTACommitResult committed = FSGDynamicTextAssetWritePipeline::Commit(prepared, commitPolicy);
        if (!committed.WasWritten())
        {
            item.Outcome = EBatchSaveOutcome::Failed;
            if (committed.Outcome == ESGDTACommitOutcome::SkippedIdentityMismatch)
            {
                item.Outcome = EBatchSaveOutcome::Skipped;
            }
            else if (committed.Outcome == ESGDTACommitOutcome::SkippedCheckedOutByOther)
            {
                item.Outcome = EBatchSaveOutcome::Skipped;
            }
            item.Reason = committed.Reason.IsEmpty() ? INVTEXT("The file could not be written.") : committed.Reason;
            continue;
        }

        item.Outcome = EBatchSaveOutcome::Saved;
        if (!row.IsPending())
        {
            item.Reason = INVTEXT("Saved the prepared values; the original edit is no longer pending at this path.");
            continue;
        }
        row.Instance->SetLoadedFileFormatVersion(committed.FormatVersionAfterWrite);
        const bool bClean = FSGDTAOpenInstanceRegistry::Get().MarkCleanIfRevisionMatches(
            row.Instance, prepared.PreparedRevision);
        FSGDynamicTextAssetEditorToolkit::NotifyFileSaved(prepared.FilePath, committed.FormatVersionAfterWrite);
        if (!bClean)
        {
            item.Reason = INVTEXT("Saved the prepared values; newer edits remain dirty.");
        }
    }

    int32 savedCount = 0;
    TArray<FString> resultLines;
    resultLines.Reserve(items.Num());
    for (int32 itemIndex = 0; itemIndex < items.Num(); ++itemIndex)
    {
        const FBatchSaveItem& item = items[itemIndex];
        const FSGDTAPreparedWrite& prepared = preparedWrites[itemIndex];
        const TCHAR* resultLabel = TEXT("Failed");
        if (item.Outcome == EBatchSaveOutcome::Saved)
        {
            ++savedCount;
            resultLabel = TEXT("Saved");
        }
        else if (item.Outcome == EBatchSaveOutcome::Skipped)
        {
            resultLabel = TEXT("Skipped");
        }

        FString line = FString::Printf(TEXT("%s: %s"), resultLabel, *GetDisplayFilePath(prepared.FilePath));
        if (!item.Reason.IsEmpty())
        {
            line += TEXT(": ") + item.Reason.ToString();
            if (Rows[itemIndex].IsCurrent())
            {
                SaveReasonByPath->Add(prepared.FilePath, item.Reason);
            }
        }
        resultLines.Add(MoveTemp(line));
    }

    const int32 attemptedCount = items.Num();
    const FText details = FText::FromString(FString::Join(resultLines, TEXT("\n")));
    FNotificationInfo notification(FText::Format(
        INVTEXT("Saved {0} of {1}"),
        FText::AsNumber(savedCount),
        FText::AsNumber(attemptedCount)));
    notification.ExpireDuration = 8.0f;
    notification.HyperlinkText = INVTEXT("View details");
    notification.Hyperlink = FSimpleDelegate::CreateLambda([details]()
    {
        FMessageDialog::Open(EAppMsgType::Ok, details, INVTEXT("Save All Results"));
    });
    FSlateNotificationManager::Get().AddNotification(notification);
    RefreshSaveState();
    return savedCount == Rows.Num();
}

void FSGDTAPropertyMatrixToolkit::RevertSelected()
{
    RevertRows(GetDirtyRows(true));
}

void FSGDTAPropertyMatrixToolkit::RevertAll()
{
    RevertRows(GetDirtyRows(false));
}

bool FSGDTAPropertyMatrixToolkit::RevertRows(const TArray<FDirtyRow>& Rows, bool bRevertOnClose)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(FSGDTAPropertyMatrixToolkit::RevertRows);

    if (Rows.IsEmpty())
    {
        return true;
    }
    if (!FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        return false;
    }

    if (!bRevertOnClose)
    {
        const FText confirm = FText::Format(
            INVTEXT("Revert {0} file(s)? Unsaved edits will be discarded."),
            FText::AsNumber(Rows.Num()));
        if (FMessageDialog::Open(EAppMsgType::YesNo, confirm, INVTEXT("Revert Dynamic Text Assets"))
            != EAppReturnType::Yes)
        {
            return false;
        }
    }

    int32 revertedCount = 0;
    TArray<FString> failures;
    for (const FDirtyRow& row : Rows)
    {
        const FString& path = row.PathKey;
        if (!row.IsCurrent())
        {
            failures.Add(GetDisplayFilePath(path) + TEXT(": The edit changed after it was listed. Review it and try again."));
            continue;
        }
        const bool bExists = FSGDynamicTextAssetFileManager::FileExists(path);
        if (bExists && FSGDTAOpenInstanceRegistry::Get().NotifyReverted(path))
        {
            SaveReasonByPath->Remove(path);
            ++revertedCount;
            continue;
        }

        const FText reason = bExists ? INVTEXT("The file could not be reloaded from disk.")
            : INVTEXT("The file no longer exists on disk.");
        SaveReasonByPath->Add(path, reason);
        failures.Add(GetDisplayFilePath(path) + TEXT(": ") + reason.ToString());
    }

    RefreshSaveState();
    if (bRevertOnClose && failures.IsEmpty())
    {
        return true;
    }
    FString summary = FString::Printf(TEXT("Reverted %d of %d file(s)."), revertedCount, Rows.Num());
    if (!failures.IsEmpty())
    {
        summary += TEXT("\n\n") + FString::Join(failures, TEXT("\n"));
    }
    FMessageDialog::Open(EAppMsgType::Ok, FText::FromString(summary), INVTEXT("Revert Results"));
    return failures.IsEmpty();
}

void FSGDTAPropertyMatrixToolkit::RefreshSaveState()
{
    if (PropertyTable.IsValid())
    {
        PropertyTable->RequestRefresh();
    }
    RefreshPropertyViews(false);
    UpdateWindowTitle();
}

void FSGDTAPropertyMatrixToolkit::HandleRegistryChanged(
    const FString& PathKey,
    ESGDTAOpenInstanceChange Change)
{
    const FString changedPathKey = FSGDTAOpenInstanceRegistry::MakePathKey(PathKey);
    if (!FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        return;
    }

    FSGDTAOpenInstanceRegistry& registry = FSGDTAOpenInstanceRegistry::Get();
    const TSharedPtr<FSGDTAOpenInstance> registeredInstance = registry.FindInstance(changedPathKey);
    for (int32 handleIndex = InstanceHandles.Num() - 1; handleIndex >= 0; --handleIndex)
    {
        const TSharedPtr<FSGDTAOpenInstanceHandle>& handle = InstanceHandles[handleIndex];
        if (!handle.IsValid())
        {
            continue;
        }

        const TSharedPtr<FSGDTAOpenInstance> instance = handle->GetInstance();
        if (!instance.IsValid())
        {
            continue;
        }

        if (instance->GetPathKey() != changedPathKey)
        {
            continue;
        }

        if (registeredInstance != instance)
        {
            SelectedPathKeys.Remove(changedPathKey);
            InstanceHandles.RemoveAt(handleIndex);
            SaveReasonByPath->Remove(changedPathKey);
            SetValidationProblemForPath(changedPathKey, false);
            bRefreshRows = true;
            RequestDeferredRefresh();
            return;
        }

        SaveReasonByPath->Remove(changedPathKey);
        if (Change != ESGDTAOpenInstanceChange::DirtyChanged)
        {
            SetValidationProblemForPath(changedPathKey, false);
            SetRowsAndRefreshColumns();
            return;
        }

        // A successful save can leave a valid warning on the unchanged object.
        if (instance->IsDirty())
        {
            SetValidationProblemForPath(changedPathKey, false);
        }
        UpdateWindowTitle();
        return;
    }

    UpdateWindowTitle();
}

void FSGDTAPropertyMatrixToolkit::HandleRegistryRenamed(
    const FString& OldPathKey,
    const FString& NewPathKey)
{
    const FString oldPathKey = FSGDTAOpenInstanceRegistry::MakePathKey(OldPathKey);
    const FString newPathKey = FSGDTAOpenInstanceRegistry::MakePathKey(NewPathKey);
    if (oldPathKey.IsEmpty())
    {
        return;
    }
    if (newPathKey.IsEmpty())
    {
        return;
    }

    for (const TSharedPtr<FSGDTAOpenInstanceHandle>& handle : InstanceHandles)
    {
        if (!handle.IsValid())
        {
            continue;
        }

        const TSharedPtr<FSGDTAOpenInstance> instance = handle->GetInstance();
        if (!instance.IsValid())
        {
            continue;
        }

        if (instance->GetPathKey() != newPathKey)
        {
            continue;
        }

        if (SelectedPathKeys.Remove(oldPathKey) > 0)
        {
            SelectedPathKeys.Add(newPathKey);
        }
        SaveReasonByPath->Remove(oldPathKey);
        SaveReasonByPath->Remove(newPathKey);
        SetValidationProblemForPath(oldPathKey, false);
        SetValidationProblemForPath(newPathKey, false);
        bRefreshRows = true;
        RequestDeferredRefresh();
        return;
    }
}

void FSGDTAPropertyMatrixToolkit::SetValidationProblemForPath(const FString& PathKey, bool bHasProblem)
{
    const FString pathKey = FSGDTAOpenInstanceRegistry::MakePathKey(PathKey);
    if (pathKey.IsEmpty())
    {
        return;
    }

    if (bHasProblem)
    {
        ValidationProblemPaths->Add(pathKey);
    }
    else
    {
        ValidationProblemPaths->Remove(pathKey);
    }
}

void FSGDTAPropertyMatrixToolkit::ReleaseRegistryHolds()
{
    if (bHasReleasedRegistryHolds)
    {
        return;
    }

    bHasReleasedRegistryHolds = true;
    PendingUndoRows.Reset();
    PendingUndoRedoOperationId.Invalidate();
    if (bIsRegisteredForUndo)
    {
        if (GEditor)
        {
            GEditor->UnregisterForUndo(this);
        }
        bIsRegisteredForUndo = false;
    }

    if (const TSharedPtr<SDockTab> ownerTab = GetMatrixHostTab())
    {
        ownerTab->SetOnPersistVisualState(SDockTab::FOnPersistVisualState());
    }
    ClearHostTabPersist();
    PendingGridRebinds.Reset();
    SelectedPathKeys.Reset();
    OPEN_MATRICES.RemoveAll([this](const TWeakPtr<FSGDTAPropertyMatrixToolkit>& WeakMatrix)
    {
        const TSharedPtr<FSGDTAPropertyMatrixToolkit> matrix = WeakMatrix.Pin();
        if (!matrix.IsValid())
        {
            return true;
        }
        return matrix.Get() == this;
    });
    FCoreDelegates::OnEndFrame.Remove(DeferredRefreshHandle);
    DeferredRefreshHandle.Reset();
    FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(ObjectPropertyChangedHandle);
    ObjectPropertyChangedHandle.Reset();

    if (PinTree.IsValid())
    {
        PinTree->SetObjects({}, true);
    }
    if (DetailsView.IsValid())
    {
        DetailsView->SetObjects(TArray<UObject*>(), true, true);
    }
    if (PropertyTable.IsValid())
    {
        ClearGridSelection();
        PropertyTable->SetObjects(TArray<UObject*>());
    }

    if (FSGDTAOpenInstanceRegistry::IsAvailable())
    {
        FSGDTAOpenInstanceRegistry& registry = FSGDTAOpenInstanceRegistry::Get();
        if (RegistryChangedHandle.IsValid())
        {
            registry.OnInstanceChanged().Remove(RegistryChangedHandle);
            RegistryChangedHandle.Reset();
        }
        if (RegistryRenamedHandle.IsValid())
        {
            registry.OnInstanceRenamed().Remove(RegistryRenamedHandle);
            RegistryRenamedHandle.Reset();
        }
        if (RegistryResetHandle.IsValid())
        {
            registry.OnInstancesReset().Remove(RegistryResetHandle);
            RegistryResetHandle.Reset();
        }

        for (const TSharedPtr<FSGDTAOpenInstanceHandle>& handle : InstanceHandles)
        {
            registry.Release(handle);
        }
    }

    InstanceHandles.Empty();
}

void FSGDTAPropertyMatrixToolkit::HandleRegistryReset()
{
    ReleaseRegistryHolds();
    UpdateWindowTitle();
}
