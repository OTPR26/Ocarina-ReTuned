    switch (RetunedFrontend::ActiveControlsSection) {
      case 1:
        if (mTopScreen) DrawFreeCamera();
        DrawNativeAim();
        if (mTopScreen) DrawTopScreenStickAiming(mTopDraft);
        break;
      case 2:
        DrawDevices();
        DrawControllerSelection();
        DrawAnalog();
        DrawCalibration();
        break;
      case 3:
        DrawProfile();
        break;
      default:
        DrawBindings();
        if (mTopScreen) {
          RetunedFrontend::SectionHeading("MENU SHORTCUTS");
          DrawTopScreenActionBindings(mTopDraft);
          RetunedFrontend::SectionHeading("ADDITIONAL GAMEPLAY CONTROLS");
          DrawTopScreenGameplay(mTopDraft);
        }
        break;
    }
