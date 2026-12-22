// Copyright Start Games, Inc. All Rights Reserved.

#include "Editor/SGDTABatchDialog.h"

#include "CoreGlobals.h"
#include "Delegates/Delegate.h"
#include "Framework/Application/SlateApplication.h"
#include "Misc/App.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Styling/AppStyle.h"
#include "Styling/CoreStyle.h"
#include "Templates/SharedPointer.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SUniformGridPanel.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SWindow.h"
#include "Widgets/Text/STextBlock.h"

namespace
{
    bool CanShowBatchDialog()
    {
        if (FApp::IsUnattended())
        {
            return false;
        }
        if (GIsRunningUnattendedScript)
        {
            return false;
        }
        if (IsRunningCommandlet())
        {
            return false;
        }
        if (IsEngineExitRequested())
        {
            return false;
        }
        return FSlateApplication::IsInitialized() && FSlateApplication::Get().CanAddModalWindow();
    }

    template <typename ChoiceType>
    FSimpleDelegate MakeBatchChoice(const TSharedRef<ChoiceType>& Choice, ChoiceType Value)
    {
        return FSimpleDelegate::CreateLambda([Choice, Value]() { *Choice = Value; });
    }

    TSharedRef<SWidget> MakeMatrixCloseSummary(const TArray<FString>& UserFacingIds)
    {
        TSharedRef<SScrollBox> assetList = SNew(SScrollBox)
            .AllowOverscroll(EAllowOverscroll::No);
        for (int32 index = 0; index < UserFacingIds.Num(); ++index)
        {
            const FText name = UserFacingIds[index].IsEmpty()
                ? INVTEXT("Unnamed DTA") : FText::AsCultureInvariant(UserFacingIds[index]);
            assetList->AddSlot()
            [
                SNew(SBorder)
                .BorderImage(FAppStyle::GetBrush(index % 2 == 0 ? TEXT("Brushes.Recessed") : TEXT("Brushes.Background")))
                .Padding(FMargin(12.0f, 6.0f))
                [
                    SNew(STextBlock)
                    .Text(name)
                    .ToolTipText(name)
                    .OverflowPolicy(ETextOverflowPolicy::Ellipsis)
                ]
            ];
        }

        return SNew(SVerticalBox)
            + SVerticalBox::Slot()
            .AutoHeight()
            .Padding(0.0f, 0.0f, 0.0f, 12.0f)
            [
                SNew(STextBlock)
                .Font(FCoreStyle::GetDefaultFontStyle(TEXT("Bold"), 12))
                .Text(INVTEXT("Save changes before closing?"))
            ]
            + SVerticalBox::Slot()
            .AutoHeight()
            [
                SNew(SBorder)
                .BorderImage(FAppStyle::GetBrush(TEXT("Brushes.Header")))
                .Padding(FMargin(12.0f, 6.0f))
                [
                    SNew(STextBlock)
                    .Font(FAppStyle::GetFontStyle(TEXT("BoldFont")))
                    .Text(FText::Format(INVTEXT("Unsaved assets ({0})"), FText::AsNumber(UserFacingIds.Num())))
                ]
            ]
            + SVerticalBox::Slot()
            .AutoHeight()
            [
                SNew(SBox)
                .MinDesiredWidth(420.0f)
                .MaxDesiredWidth(620.0f)
                .MaxDesiredHeight(224.0f)
                [
                    assetList
                ]
            ]
            + SVerticalBox::Slot()
            .AutoHeight()
            .Padding(0.0f, 12.0f, 0.0f, 0.0f)
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot()
                .AutoWidth()
                .VAlign(VAlign_Center)
                .Padding(0.0f, 0.0f, 8.0f, 0.0f)
                [
                    SNew(SImage)
                    .Image(FAppStyle::GetBrush(TEXT("Icons.WarningWithColor")))
                ]
                + SHorizontalBox::Slot()
                .AutoWidth()
                .VAlign(VAlign_Center)
                [
                    SNew(STextBlock)
                    .Text(INVTEXT("Revert reloads the listed assets from disk in all open editors."))
                ]
            ];
    }

    class SSGDTABatchDecisionView final : public SCompoundWidget
    {
    public:
        SLATE_BEGIN_ARGS(SSGDTABatchDecisionView) {}
            SLATE_ARGUMENT(FText, Message)
            SLATE_ARGUMENT(TArray<FString>, Paths)
            SLATE_ARGUMENT(TArray<FString>, UserFacingIds)
            SLATE_ARGUMENT(bool, bHasCheckboxes)
            SLATE_EVENT(FSimpleDelegate, OnSaveAll)
            SLATE_EVENT(FSimpleDelegate, OnSaveWithoutWarned)
            SLATE_EVENT(FSimpleDelegate, OnSaveRemaining)
            SLATE_EVENT(FSimpleDelegate, OnMakeWritable)
            SLATE_EVENT(FSimpleDelegate, OnSkip)
            SLATE_EVENT(FSimpleDelegate, OnRevert)
            SLATE_EVENT(FSimpleDelegate, OnCancel)
        SLATE_END_ARGS()

        void Construct(const FArguments& Args)
        {
            Message = Args._Message;
            Paths = Args._Paths;
            OnSaveAll = Args._OnSaveAll;
            OnSaveWithoutWarned = Args._OnSaveWithoutWarned;
            OnSaveRemaining = Args._OnSaveRemaining;
            OnMakeWritable = Args._OnMakeWritable;
            OnSkip = Args._OnSkip;
            OnRevert = Args._OnRevert;
            OnCancel = Args._OnCancel;

            TSharedRef<SVerticalBox> contents = SNew(SVerticalBox);
            if (!Args._UserFacingIds.IsEmpty())
            {
                contents->AddSlot()
                    .AutoHeight()
                    .Padding(0.0f, 0.0f, 0.0f, 16.0f)
                    [
                        MakeMatrixCloseSummary(Args._UserFacingIds)
                    ];
            }
            else if (Args._bHasCheckboxes)
            {
                contents->AddSlot()
                    .AutoHeight()
                    .Padding(0.0f, 0.0f, 0.0f, 10.0f)
                    [
                        SNew(STextBlock)
                        .Text(Message)
                        .AutoWrapText(true)
                    ];

                TSharedRef<SScrollBox> pathList = SNew(SScrollBox);
                for (const FString& path : Paths)
                {
                    TSharedRef<uint8> checked = MakeShared<uint8>(1);
                    CheckboxStates.Add(path, checked);
                    pathList->AddSlot()
                    [
                        SNew(SCheckBox)
                        .IsChecked(ECheckBoxState::Checked)
                        .OnCheckStateChanged_Lambda([checked](ECheckBoxState State)
                        {
                            *checked = State == ECheckBoxState::Checked ? 1 : 0;
                        })
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(path))
                        ]
                    ];
                }
                contents->AddSlot()
                    .FillHeight(1.0f)
                    .Padding(0.0f, 0.0f, 0.0f, 8.0f)
                    [
                        pathList
                    ];
            }
            else
            {
                contents->AddSlot()
                    .FillHeight(1.0f)
                    .Padding(0.0f, 0.0f, 0.0f, 10.0f)
                    [
                        SNew(SScrollBox)
                        + SScrollBox::Slot()
                        [
                            SNew(STextBlock)
                            .Text(Message)
                            .AutoWrapText(true)
                        ]
                    ];
            }

            TSharedRef<SUniformGridPanel> buttons = SNew(SUniformGridPanel)
                .SlotPadding(FMargin(4.0f, 0.0f));
            int32 column = 0;
            if (OnSaveAll.IsBound())
            {
                AddButton(buttons, column++, INVTEXT("Save All"), OnSaveAll,
                    INVTEXT("Save the listed assets and close the matrix if all saves succeed."));
            }
            if (OnSaveWithoutWarned.IsBound())
            {
                AddButton(buttons, column++, INVTEXT("Save Without Warned Files"), OnSaveWithoutWarned);
            }
            if (OnSaveRemaining.IsBound())
            {
                AddButton(buttons, column++, INVTEXT("Save Remaining Files"), OnSaveRemaining);
            }
            if (OnMakeWritable.IsBound())
            {
                AddButton(buttons, column++, INVTEXT("Make Writable"), OnMakeWritable);
                AddButton(buttons, column++, INVTEXT("Skip"), OnSkip);
            }
            if (OnRevert.IsBound())
            {
                buttons->SetMinDesiredSlotWidth(96.0f);
                buttons->SetMinDesiredSlotHeight(28.0f);
                AddButton(buttons, column++, INVTEXT("Revert"), OnRevert,
                    INVTEXT("Reload the listed assets from disk in all open editors, then close the matrix."));
            }
            AddButton(buttons, column, INVTEXT("Cancel"), OnCancel,
                INVTEXT("Keep the matrix open without saving or reverting changes."));

            contents->AddSlot()
                .AutoHeight()
                .HAlign(HAlign_Right)
                [
                    buttons
                ];

            ChildSlot
            [
                SNew(SBorder)
                .BorderImage(FAppStyle::GetBrush("Brushes.Panel"))
                .Padding(16.0f)
                [
                    contents
                ]
            ];
        }

        template <typename ChoiceType>
        ChoiceType ShowModal(const TSharedRef<SWindow>& InWindow, const TSharedRef<ChoiceType>& Choice)
        {
            Window = InWindow;
            InWindow->SetContent(AsShared());
            InWindow->GetOnWindowClosedEvent().AddSP(this, &SSGDTABatchDecisionView::HandleWindowClosed);

            FSlateApplication& slate = FSlateApplication::Get();
            slate.AddModalWindow(InWindow, slate.GetActiveTopLevelWindow());
            if (bWindowClosed)
            {
                return *Choice;
            }

            // A slow-task modal can end Slate's loop while this decision is still open.
            SetEnabled(false);
            if (InWindow->IsModalWindow() && FSlateApplication::IsInitialized())
            {
                // Slate destroys children recursively. Let a nested modal finish on its own.
                if (!InWindow->GetChildWindows().IsEmpty())
                {
                    DeferredCloseHandle = slate.OnPreTick().AddSP(this, &SSGDTABatchDecisionView::DismissInterruptedWindow);
                }
                else if (!slate.IsWindowInDestroyQueue(InWindow))
                {
                    InWindow->RequestDestroyWindow();
                }
            }
            return ChoiceType::Cancel;
        }

        TArray<FString> GetCheckedPaths() const
        {
            TArray<FString> checkedPaths;
            for (const TPair<FString, TSharedRef<uint8>>& pair : CheckboxStates)
            {
                if (*pair.Value != 0)
                {
                    checkedPaths.Add(pair.Key);
                }
            }
            return checkedPaths;
        }

    private:
        void AddButton(const TSharedRef<SUniformGridPanel>& Buttons, int32 Column, const FText& Label,
            const FSimpleDelegate& Action, const FText& MatrixCloseToolTip = FText::GetEmpty())
        {
            TSharedRef<SButton> button = SNew(SButton)
                .ButtonStyle(&FAppStyle::Get(), Column == 0 ? "PrimaryButton" : "Button")
                .Text(Label)
                .OnClicked(this, &SSGDTABatchDecisionView::HandleButtonClicked, Action);
            if (OnRevert.IsBound())
            {
                button->SetHAlign(HAlign_Center);
                button->SetVAlign(VAlign_Center);
                button->SetToolTipText(MatrixCloseToolTip);
            }
            Buttons->AddSlot(Column, 0)
            [
                button
            ];
        }

        FReply HandleButtonClicked(FSimpleDelegate Action)
        {
            if (IsEnabled())
            {
                if (TSharedPtr<SWindow> window = GetClosableDialog())
                {
                    SetEnabled(false);
                    Action.ExecuteIfBound();
                    window->RequestDestroyWindow();
                }
            }
            return FReply::Handled();
        }

        TSharedPtr<SWindow> GetClosableDialog() const
        {
            TSharedPtr<SWindow> window = Window.Pin();
            if (!window.IsValid())
            {
                return nullptr;
            }
            FSlateApplication& slate = FSlateApplication::Get();
            if (window != slate.GetActiveModalWindow())
            {
                return nullptr;
            }
            // A closing child leaves the modal stack before it leaves the window tree.
            if (!window->GetChildWindows().IsEmpty())
            {
                return nullptr;
            }
            if (slate.IsWindowInDestroyQueue(window.ToSharedRef()))
            {
                return nullptr;
            }
            return window;
        }

        void DismissInterruptedWindow(float)
        {
            if (TSharedPtr<SWindow> window = GetClosableDialog())
            {
                window->RequestDestroyWindow();
            }
        }

        void HandleWindowClosed(const TSharedRef<SWindow>&)
        {
            bWindowClosed = true;
            Window.Reset();
            if (DeferredCloseHandle.IsValid())
            {
                FSlateApplication::Get().OnPreTick().Remove(DeferredCloseHandle);
                DeferredCloseHandle.Reset();
            }
        }

        FText Message = FText::GetEmpty();
        TArray<FString> Paths = {};
        TMap<FString, TSharedRef<uint8>> CheckboxStates = {};
        TWeakPtr<SWindow> Window = nullptr;
        FSimpleDelegate OnSaveAll;
        FSimpleDelegate OnSaveWithoutWarned;
        FSimpleDelegate OnSaveRemaining;
        FSimpleDelegate OnMakeWritable;
        FSimpleDelegate OnSkip;
        FSimpleDelegate OnRevert;
        FSimpleDelegate OnCancel;
        FDelegateHandle DeferredCloseHandle = {};
        uint8 bWindowClosed : 1 = false;
    };

    TSharedRef<SWindow> MakeDialogWindow(const FText& Title, ESizingRule SizingRule = ESizingRule::UserSized)
    {
        return SNew(SWindow)
            .Title(Title)
            .SizingRule(SizingRule)
            .ClientSize(SizingRule == ESizingRule::Autosized ? FVector2D::ZeroVector : FVector2D(760.0f, 460.0f))
            .SupportsMinimize(false)
            .SupportsMaximize(false);
    }
}

ESGDTABatchValidationChoice FSGDTABatchDialog::ShowValidationReport(const FText& Report, bool bHasWarnings)
{
    if (!CanShowBatchDialog())
    {
        return ESGDTABatchValidationChoice::Cancel;
    }
    const auto choice = MakeShared<ESGDTABatchValidationChoice>(ESGDTABatchValidationChoice::Cancel);
    TSharedRef<SWindow> window = MakeDialogWindow(INVTEXT("Dynamic Text Asset Save Report"));
    TSharedPtr<SSGDTABatchDecisionView> view;
    if (!bHasWarnings)
    {
        view = SNew(SSGDTABatchDecisionView)
            .Message(Report)
            .bHasCheckboxes(false)
            .OnSaveRemaining(MakeBatchChoice(choice, ESGDTABatchValidationChoice::SaveRemainingFiles))
            .OnCancel(MakeBatchChoice(choice, ESGDTABatchValidationChoice::Cancel));
    }
    else
    {
        view = SNew(SSGDTABatchDecisionView)
            .Message(Report)
            .bHasCheckboxes(false)
            .OnSaveAll(MakeBatchChoice(choice, ESGDTABatchValidationChoice::SaveAll))
            .OnSaveWithoutWarned(MakeBatchChoice(choice, ESGDTABatchValidationChoice::SaveWithoutWarnedFiles))
            .OnCancel(MakeBatchChoice(choice, ESGDTABatchValidationChoice::Cancel));
    }

    return view->ShowModal(window, choice);
}

ESGDTAReadOnlyChoice FSGDTABatchDialog::ShowReadOnlyFiles(
    const TArray<FString>& FilePaths,
    TArray<FString>& OutMakeWritablePaths)
{
    if (!CanShowBatchDialog())
    {
        OutMakeWritablePaths.Reset();
        return ESGDTAReadOnlyChoice::Cancel;
    }
    const auto choice = MakeShared<ESGDTAReadOnlyChoice>(ESGDTAReadOnlyChoice::Cancel);
    TSharedRef<SWindow> window = MakeDialogWindow(INVTEXT("Read-Only Dynamic Text Assets"));
    TSharedRef<SSGDTABatchDecisionView> view = SNew(SSGDTABatchDecisionView)
        .Message(INVTEXT("These files are still read-only after source control checkout. Choose files to make writable, skip them, or cancel the batch."))
        .Paths(FilePaths)
        .bHasCheckboxes(true)
        .OnMakeWritable(MakeBatchChoice(choice, ESGDTAReadOnlyChoice::MakeWritable))
        .OnSkip(MakeBatchChoice(choice, ESGDTAReadOnlyChoice::Skip))
        .OnCancel(MakeBatchChoice(choice, ESGDTAReadOnlyChoice::Cancel));
    const ESGDTAReadOnlyChoice result = view->ShowModal(window, choice);
    OutMakeWritablePaths = result == ESGDTAReadOnlyChoice::MakeWritable ? view->GetCheckedPaths() : TArray<FString>();
    return result;
}

ESGDTAMatrixCloseChoice FSGDTABatchDialog::ShowMatrixClosePrompt(const TArray<FString>& UserFacingIds)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(FSGDTABatchDialog::ShowMatrixClosePrompt);

    if (UserFacingIds.IsEmpty())
    {
        return ESGDTAMatrixCloseChoice::Cancel;
    }
    if (!CanShowBatchDialog())
    {
        return ESGDTAMatrixCloseChoice::Cancel;
    }

    const auto choice = MakeShared<ESGDTAMatrixCloseChoice>(ESGDTAMatrixCloseChoice::Cancel);
    TSharedRef<SWindow> window = MakeDialogWindow(INVTEXT("Close Property Matrix"), ESizingRule::Autosized);
    TSharedRef<SSGDTABatchDecisionView> view = SNew(SSGDTABatchDecisionView)
        .UserFacingIds(UserFacingIds)
        .bHasCheckboxes(false)
        .OnSaveAll(MakeBatchChoice(choice, ESGDTAMatrixCloseChoice::SaveAll))
        .OnRevert(MakeBatchChoice(choice, ESGDTAMatrixCloseChoice::Revert))
        .OnCancel(MakeBatchChoice(choice, ESGDTAMatrixCloseChoice::Cancel));
    return view->ShowModal(window, choice);
}
