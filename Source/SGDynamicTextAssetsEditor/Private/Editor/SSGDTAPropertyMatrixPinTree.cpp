// Copyright Start Games, Inc. All Rights Reserved.

#include "Editor/SSGDTAPropertyMatrixPinTree.h"

#include "DetailsViewArgs.h"
#include "IDetailPropertyRow.h"
#include "IDetailTreeNode.h"
#include "InputCoreTypes.h"
#include "IPropertyRowGenerator.h"
#include "Modules/ModuleManager.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "PropertyPath.h"
#include "SSimpleButton.h"
#include "Styling/AppStyle.h"
#include "UObject/UnrealType.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SSearchBox.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SNullWidget.h"
#include "Widgets/Text/STextBlock.h"
#include "Widgets/Views/SExpanderArrow.h"
#include "Widgets/Views/SHeaderRow.h"
#include "Widgets/Views/STableRow.h"
#include "Widgets/Views/STreeView.h"

namespace
{
    const FName MATRIX_PIN_COLUMN(TEXT("Pin"));
    const FName MATRIX_NAME_COLUMN(TEXT("Name"));
    const FName MATRIX_VALUE_COLUMN(TEXT("Value"));

    /** Filter permanent restrictions here. A false edit condition may have its own inline toggle. */
    bool IsMatrixInstanceProperty(const TSharedPtr<IPropertyHandle>& Handle)
    {
        if (!Handle.IsValid())
        {
            return false;
        }

        if (!Handle->IsValidHandle())
        {
            return false;
        }

        const FProperty* property = Handle->GetProperty();
        if (!property)
        {
            return false;
        }

        // Array elements inherit editability from the container, not necessarily its CPF_Edit flag.
        const FProperty* owner = property->GetOwnerProperty();
        return owner->HasAnyPropertyFlags(CPF_Edit)
            && !owner->HasAnyPropertyFlags(CPF_EditConst | CPF_DisableEditOnInstance);
    }

    FString GetMatrixExpansionKey(const TSharedRef<IDetailTreeNode>& Node)
    {
        if (Node->GetNodeType() == EDetailNodeType::Category)
        {
            return TEXT("Category:") + Node->GetNodeName().ToString();
        }

        const TSharedPtr<IDetailPropertyRow> row = Node->GetRow();
        const TSharedPtr<IPropertyHandle> handle = row.IsValid() ? row->GetPropertyHandle() : nullptr;
        return IsMatrixInstanceProperty(handle) ? FString(handle->GetPropertyPath()) : FString();
    }

    /** One native editor pair per visible property, independent of the column button. */
    class SSGDTAMatrixPropertyRow final : public SMultiColumnTableRow<TSharedPtr<IDetailTreeNode>>
    {
    public:
        SLATE_BEGIN_ARGS(SSGDTAMatrixPropertyRow)
        { }
            SLATE_EVENT(SSGDTAPropertyMatrixPinTree::FIsPinned, IsPinned)
            SLATE_EVENT(SSGDTAPropertyMatrixPinTree::FTogglePin, OnTogglePin)
        SLATE_END_ARGS()

        /** Keep the generator's name, value and edit condition widgets together. */
        void Construct(const FArguments& InArgs, const TSharedRef<STableViewBase>& OwnerTable,
            const TSharedRef<IDetailTreeNode>& Node)
        {
            IsPinned = InArgs._IsPinned;
            OnTogglePin = InArgs._OnTogglePin;
            const TSharedPtr<IDetailPropertyRow> row = Node->GetRow();
            Handle = row.IsValid() ? row->GetPropertyHandle() : nullptr;
            if (IsMatrixInstanceProperty(Handle))
            {
                Path = Handle->CreateFPropertyPath();
                NodeWidgets = Node->CreateNodeWidgets();
            }
            FSuperRowType::Construct(FTableRowArgs().Padding(FMargin(0.0f, 1.0f)), OwnerTable);
        }

        // SMultiColumnTableRow overrides
        virtual TSharedRef<SWidget> GenerateWidgetForColumn(const FName& ColumnName) override
        {
            if (!IsMatrixInstanceProperty(Handle))
            {
                return SNullWidget::NullWidget;
            }

            if (ColumnName == MATRIX_PIN_COLUMN)
            {
                return SNew(SSimpleButton)
                    .Visibility(this, &SSGDTAMatrixPropertyRow::GetPinVisibility)
                    .Icon(this, &SSGDTAMatrixPropertyRow::GetPinIcon)
                    .ToolTipText(INVTEXT("Toggle column (or middle-click the property)"))
                    .OnClicked(this, &SSGDTAMatrixPropertyRow::TogglePin);
            }

            if (ColumnName == MATRIX_NAME_COLUMN)
            {
                return SNew(SHorizontalBox)
                    + SHorizontalBox::Slot()
                    .AutoWidth()
                    [
                        SNew(SExpanderArrow, SharedThis(this))
                    ]
                    + SHorizontalBox::Slot()
                    .AutoWidth()
                    .VAlign(VAlign_Center)
                    [
                        NodeWidgets.EditConditionWidget.IsValid()
                            ? NodeWidgets.EditConditionWidget.ToSharedRef() : SNullWidget::NullWidget
                    ]
                    + SHorizontalBox::Slot()
                    .VAlign(VAlign_Center)
                    [
                        SNew(SBox)
                        .IsEnabled(this, &SSGDTAMatrixPropertyRow::CanEditProperty)
                        [
                            NodeWidgets.NameWidget.IsValid()
                                ? NodeWidgets.NameWidget.ToSharedRef() : Handle->CreatePropertyNameWidget()
                        ]
                    ];
            }

            if (ColumnName == MATRIX_VALUE_COLUMN && NodeWidgets.ValueWidget.IsValid())
            {
                return SNew(SBox)
                    .VAlign(VAlign_Center)
                    .Padding(FMargin(4.0f, 0.0f))
                    .IsEnabled(this, &SSGDTAMatrixPropertyRow::CanEditProperty)
                    [
                        NodeWidgets.ValueWidget.ToSharedRef()
                    ];
            }

            return SNullWidget::NullWidget;
        }

        virtual FReply OnMouseButtonUp(const FGeometry& Geometry, const FPointerEvent& MouseEvent) override
        {
            if (MouseEvent.GetEffectingButton() == EKeys::MiddleMouseButton)
            {
                return TogglePin();
            }

            return FSuperRowType::OnMouseButtonUp(Geometry, MouseEvent);
        }

        virtual void ResetRow() override
        {
            // Released rows can outlive the refresh until Slate lays out the tree again.
            Path.Reset();
            Handle.Reset();
            SetEnabled(false);
            FSuperRowType::ResetRow();
        }
        // ~SMultiColumnTableRow overrides

    private:
        bool CanEditProperty() const
        {
            if (!Handle.IsValid())
            {
                return false;
            }

            return Handle->IsValidHandle() && Handle->IsEditable();
        }

        bool CanTogglePin() const
        {
            if (!CanEditProperty())
            {
                return false;
            }

            if (!NodeWidgets.ValueWidget.IsValid())
            {
                return false;
            }

            if (!NodeWidgets.ValueWidget->IsEnabled())
            {
                return false;
            }

            return Path.IsValid() && Path->IsValid();
        }

        EVisibility GetPinVisibility() const
        {
            return CanTogglePin() ? EVisibility::Visible : EVisibility::Collapsed;
        }

        const FSlateBrush* GetPinIcon() const
        {
            if (CanTogglePin() && IsPinned.IsBound())
            {
                if (IsPinned.Execute(Path.ToSharedRef()))
                {
                    return FAppStyle::GetBrush(TEXT("Icons.Pinned"));
                }
            }

            return FAppStyle::GetBrush(TEXT("Icons.Unpinned"));
        }

        FReply TogglePin() const
        {
            if (!CanTogglePin())
            {
                return FReply::Unhandled();
            }

            OnTogglePin.ExecuteIfBound(Path.ToSharedRef());
            return FReply::Handled();
        }

        FNodeWidgets NodeWidgets = {};
        SSGDTAPropertyMatrixPinTree::FIsPinned IsPinned = {};
        SSGDTAPropertyMatrixPinTree::FTogglePin OnTogglePin = {};
        TSharedPtr<IPropertyHandle> Handle = nullptr;
        TSharedPtr<FPropertyPath> Path = nullptr;
    };
}

void SSGDTAPropertyMatrixPinTree::Construct(const FArguments& InArgs)
{
    IsPinned = InArgs._IsPinned;
    OnTogglePin = InArgs._OnTogglePin;

    FPropertyRowGeneratorArgs args;
    args.bAllowMultipleTopLevelObjects = false;
    args.DefaultsOnlyVisibility = EEditDefaultsOnlyNodeVisibility::Hide;
    FPropertyEditorModule& propertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
    RowGenerator = propertyEditor.CreatePropertyRowGenerator(args);
    RowGenerator->OnRowsRefreshed().AddSP(this, &SSGDTAPropertyMatrixPinTree::HandleRowsRefreshed);

    ChildSlot
    [
        SNew(SVerticalBox)
        + SVerticalBox::Slot()
        .AutoHeight()
        .Padding(5.0f)
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot()
            .Padding(0.0f, 0.0f, 3.0f, 0.0f)
            [
                SNew(SSearchBox)
                .HintText(INVTEXT("Search"))
                .OnTextChanged(this, &SSGDTAPropertyMatrixPinTree::HandleSearchChanged)
            ]
            + SHorizontalBox::Slot()
            .AutoWidth()
            .VAlign(VAlign_Center)
            [
                SNew(SSimpleButton)
                .Icon(this, &SSGDTAPropertyMatrixPinTree::GetLockIcon)
                .ToolTipText(INVTEXT("Lock Pinned Columns to the current objects"))
                .OnClicked(this, &SSGDTAPropertyMatrixPinTree::ToggleLock)
            ]
        ]
        + SVerticalBox::Slot()
        .FillHeight(1.0f)
        .Padding(0.0f, 5.0f, 0.0f, 0.0f)
        [
            SAssignNew(TreeView, STreeView<FNodePtr>)
            .TreeItemsSource(&RootNodes)
            .SelectionMode(ESelectionMode::None)
            .OnGetChildren(this, &SSGDTAPropertyMatrixPinTree::GetNodeChildren)
            .OnGenerateRow(this, &SSGDTAPropertyMatrixPinTree::GenerateRow)
            .OnExpansionChanged(this, &SSGDTAPropertyMatrixPinTree::HandleExpansionChanged)
            .HeaderRow
            (
                SNew(SHeaderRow)
                + SHeaderRow::Column(MATRIX_PIN_COLUMN)
                .FixedWidth(24.0f)
                .HAlignHeader(HAlign_Center)
                .VAlignHeader(VAlign_Center)
                .VAlignCell(VAlign_Center)
                [
                    SNew(SImage)
                    .Image(FAppStyle::GetBrush(TEXT("Icons.Unpinned")))
                    .ToolTipText(INVTEXT("Pin properties as columns"))
                ]
                + SHeaderRow::Column(MATRIX_NAME_COLUMN)
                .DefaultLabel(INVTEXT("Name"))
                .FillWidth(0.5f)
                + SHeaderRow::Column(MATRIX_VALUE_COLUMN)
                .DefaultLabel(INVTEXT("Value"))
                .FillWidth(1.0f)
            )
        ]
    ];
}

void SSGDTAPropertyMatrixPinTree::SetObjects(const TArray<UObject*>& Objects, bool bForceRefresh)
{
    LatestTargets.Reset(Objects.Num());
    for (UObject* object : Objects)
    {
        if (IsValid(object))
        {
            LatestTargets.Add(object);
        }
    }

    if (bLocked && !bForceRefresh)
    {
        if (!LatestTargets.IsEmpty())
        {
            return;
        }
    }

    bLocked = false;
    ApplyTargets(bForceRefresh);
}

void SSGDTAPropertyMatrixPinTree::SetRootPath(const TSharedRef<FPropertyPath>& InRootPath)
{
    if (RootPath.IsValid() && FPropertyPath::AreEqual(RootPath.ToSharedRef(), InRootPath))
    {
        return;
    }

    RootPath = InRootPath;
    HandleRowsRefreshed();
}

void SSGDTAPropertyMatrixPinTree::ApplyTargets(bool bForceRefresh)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(SSGDTAPropertyMatrixPinTree::ApplyTargets);

    if (!bForceRefresh && LatestTargets == RowGenerator->GetSelectedObjects())
    {
        return;
    }

    const TArray<TWeakObjectPtr<UObject>>& targets = bLocked ? RowGenerator->GetSelectedObjects() : LatestTargets;
    TArray<UObject*> objects;
    objects.Reserve(targets.Num());
    for (const TWeakObjectPtr<UObject>& target : targets)
    {
        if (UObject* object = target.Get())
        {
            objects.Add(object);
        }
    }

    RowGenerator->SetObjects(objects);
}

void SSGDTAPropertyMatrixPinTree::RefreshValues()
{
    if (RowGenerator->GetSelectedObjects().Num() > 1)
    {
        ApplyTargets(true);
    }
    else
    {
        RowGenerator->InvalidateCachedState();
    }
}

FReply SSGDTAPropertyMatrixPinTree::ToggleLock()
{
    if (bLocked)
    {
        bLocked = false;
        ApplyTargets(false);
    }
    else
    {
        bLocked = !RowGenerator->GetSelectedObjects().IsEmpty();
    }

    return FReply::Handled();
}

const FSlateBrush* SSGDTAPropertyMatrixPinTree::GetLockIcon() const
{
    return FAppStyle::GetBrush(bLocked ? TEXT("PropertyWindow.Locked") : TEXT("PropertyWindow.Unlocked"));
}

void SSGDTAPropertyMatrixPinTree::HandleSearchChanged(const FText& Text)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(SSGDTAPropertyMatrixPinTree::HandleSearchChanged);

    TArray<FString> terms;
    Text.ToString().ParseIntoArrayWS(terms);
    bFiltering = !terms.IsEmpty();
    // The generator retains its filter across SetObjects and broadcasts OnRowsRefreshed.
    RowGenerator->FilterNodes(terms);
}

void SSGDTAPropertyMatrixPinTree::HandleRowsRefreshed()
{
    TRACE_CPUPROFILER_EVENT_SCOPE(SSGDTAPropertyMatrixPinTree::HandleRowsRefreshed);

    TreeView->ClearExpandedItems();
    TreeView->RebuildList();
    RootNodes.Reset();
    ChildrenByNode.Reset();
    const bool bHasRoot = RootPath.IsValid() && RootPath->IsValid();
    CollectNodes(RowGenerator->GetRootTreeNodes(), RootNodes, bHasRoot ? RootPath.Get() : nullptr);
}

void SSGDTAPropertyMatrixPinTree::CollectNodes(const TArray<TSharedRef<IDetailTreeNode>>& Nodes,
    TArray<FNodePtr>& OutNodes, const FPropertyPath* RootToFind)
{
    for (const TSharedRef<IDetailTreeNode>& node : Nodes)
    {
        const bool bCategory = node->GetNodeType() == EDetailNodeType::Category;
        const TSharedPtr<IDetailPropertyRow> row = node->GetNodeType() == EDetailNodeType::Item ? node->GetRow() : nullptr;
        if (row.IsValid() && !IsMatrixInstanceProperty(row->GetPropertyHandle()))
        {
            continue;
        }

        TArray<TSharedRef<IDetailTreeNode>> children;
        node->GetChildren(children);
        if (RootToFind)
        {
            if (row.IsValid())
            {
                const TSharedPtr<FPropertyPath> path = row->GetPropertyHandle()->CreateFPropertyPath();
                if (path.IsValid() && *path == *RootToFind)
                {
                    CollectNodes(children, OutNodes);
                    return;
                }
            }
            CollectNodes(children, OutNodes, RootToFind);
            if (!OutNodes.IsEmpty())
            {
                return;
            }
            continue;
        }

        if (!bCategory && !row.IsValid())
        {
            // Keep grouped properties, but never turn a customization's controls into rows.
            CollectNodes(children, OutNodes);
            continue;
        }

        TArray<FNodePtr> visibleChildren;
        CollectNodes(children, visibleChildren);
        if (bCategory && visibleChildren.IsEmpty())
        {
            continue;
        }

        OutNodes.Add(node);
        if (!visibleChildren.IsEmpty())
        {
            ChildrenByNode.Add(node, MoveTemp(visibleChildren));
            bool bExpand = true;
            if (!bFiltering)
            {
                const bool* saved = ExpansionState.Find(GetMatrixExpansionKey(node));
                bExpand = saved ? *saved : !node->GetInitiallyCollapsed();
            }
            TreeView->SetItemExpansion(node, bExpand);
        }
    }
}

void SSGDTAPropertyMatrixPinTree::GetNodeChildren(FNodePtr Node, TArray<FNodePtr>& OutChildren) const
{
    if (const TArray<FNodePtr>* children = ChildrenByNode.Find(Node))
    {
        OutChildren.Append(*children);
    }
}

void SSGDTAPropertyMatrixPinTree::HandleExpansionChanged(FNodePtr Node, bool bExpanded)
{
    if (!bFiltering && Node.IsValid())
    {
        const FString key = GetMatrixExpansionKey(Node.ToSharedRef());
        if (!key.IsEmpty())
        {
            ExpansionState.Add(key, bExpanded);
        }
    }
}

TSharedRef<ITableRow> SSGDTAPropertyMatrixPinTree::GenerateRow(FNodePtr Node, const TSharedRef<STableViewBase>& OwnerTable)
{
    if (Node->GetNodeType() == EDetailNodeType::Category)
    {
        TSharedPtr<SWidget> label = Node->CreateNodeWidgets().NameWidget;
        if (!label.IsValid())
        {
            label = SNew(STextBlock)
                .Text(FText::FromString(FName::NameToDisplayString(Node->GetNodeName().ToString(), false)));
        }

        const TSharedRef<STableRow<FNodePtr>> row = SNew(STableRow<FNodePtr>, OwnerTable);
        row->SetBorderImage(FAppStyle::GetBrush(TEXT("Brushes.Header")));
        row->SetContent(
            SNew(SButton)
            .ButtonStyle(FAppStyle::Get(), TEXT("NoBorder"))
            .HAlign(HAlign_Left)
            .ContentPadding(FMargin(4.0f, 3.0f))
            .OnClicked_Lambda([weakRow = TWeakPtr<ITableRow>(row)]()
            {
                if (const TSharedPtr<ITableRow> category = weakRow.Pin())
                {
                    category->ToggleExpansion();
                }
                return FReply::Handled();
            })
            [
                label.ToSharedRef()
            ]);
        return row;
    }

    return SNew(SSGDTAMatrixPropertyRow, OwnerTable, Node.ToSharedRef())
        .IsPinned(IsPinned)
        .OnTogglePin(OnTogglePin);
}
