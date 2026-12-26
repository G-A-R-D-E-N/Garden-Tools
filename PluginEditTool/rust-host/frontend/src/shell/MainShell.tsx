import { openNewWorkspaceWindowWithStatus } from '../popout/hkxPopoutProtocol';
import ChatPanel from './ChatPanel';
import TopBar from './TopBar';
import ToolHub from './ToolHub';
import WelcomeDialog from './WelcomeDialog';
import { useWelcome } from './community';
import DetailRail from './DetailRail';
import StatusBar from './StatusBar';
import EnvLoadingOverlay from './EnvLoadingOverlay';
import { WorkbenchActiveContext } from './workbenchContext';
import WorkbenchPane from './WorkbenchPane';
import MainShellModals from './MainShellModals';
import { useMainShellController, buildRecordsProps, computeShellViewMeta } from './useMainShellController';
import { recordTabId } from './recordsWorkspaceTypes';
import { useGuardedCloseTab } from './useGuardedCloseTab';
import './MainShell.css';

export default function MainShell() {
  const c = useMainShellController();
  const { s, startup, layout, rec, env, recordNav, bridge, search, actions, tour } = c;
  const recordsProps = buildRecordsProps(c);
  const meta = computeShellViewMeta(c);
  const closeTab = useGuardedCloseTab(s.handleCloseTab);
  const welcome = useWelcome();

  return (
    <div className={meta.shellClass}>
      {env.envLoading && <EnvLoadingOverlay status={s.status} progress={s.progress} cancelling={env.envCancelling} onCancel={env.cancelEnvLoad} />}

      <TopBar
        activeView={s.activeView} openTabs={s.openTabs} settingsOpen={s.showSettings} debugChecksOn={startup.debugChecksOn}
        hasRecord={Boolean(rec.openRecord)} recordTitle={rec.openRecord?.title ?? ''}
        onSelectMenu={s.handleSelectMenu} onCloseTab={id => void closeTab(id)}
        onCloseRecord={() => { if (rec.openRecord) rec.closeRecordTab(recordTabId(rec.openRecord)); }}
        onOpenSettings={() => { s.setSettingsSection(undefined); s.setShowSettings(true); }}
        onOpenHelp={() => s.setShowHelp(true)} onToggleRail={() => layout.setRailVisible(v => !v)} railVisible={layout.railVisible}
        onToggleChat={layout.toggleChat} chatVisible={layout.chatVisible}
        isDark={layout.isDark} onToggleTheme={() => layout.setIsDark(v => !v)}
        onSearch={search.commandSearch} onOpenHit={c.openHit}
        updateAvailableVersion={meta.updateAvailableVersion}
        onOpenUpdates={() => { s.setSettingsSection('updates'); s.setShowSettings(true); }}
        onDismissUpdate={() => startup.setUpdateDismissed(true)} onNewWindow={() => openNewWorkspaceWindowWithStatus(s.setStatus)}
        onNavBack={recordNav.back} onNavForward={recordNav.forward} canNavBack={recordNav.canBack} canNavForward={recordNav.canForward}
      />

      <main className="main-area">
        {s.activeView === 'home' && (
          <ToolHub
            debugChecksOn={startup.debugChecksOn} openTabs={s.openTabs}
            pluginCount={meta.pluginCount} totalRecords={meta.totalRecords}
            mo2Loaded={meta.mo2Loaded} mo2Profile={env.mo2Status?.profile}
            onSelectMenu={s.handleSelectMenu} onOpenLoadGame={() => s.setShowLoadGame(true)}
            onOpenRecords={() => s.ensureTabActive('records')} onStartTour={tour.startTour}
            onShowWelcome={welcome.show}
            errorStr={s.errorStr} onClearError={() => s.setErrorStr('')}
          />
        )}

        {s.openTabs.map(tabId => (
          <div key={tabId} className="workbench-dock-pane" style={{ display: s.activeView === tabId ? 'flex' : 'none' }} aria-label={tabId === 'save-cleaner' ? 'Save Cleaner workspace' : undefined}>
            <WorkbenchActiveContext.Provider value={s.activeView === tabId}>
              <WorkbenchPane
                id={tabId} recordsProps={recordsProps} envLoads={env.envLoads} debugChecksOn={startup.debugChecksOn} openTabs={s.openTabs}
                mcpFeed={bridge.mcpFeed} mcpActive={bridge.mcpActive}
                nifRequest={s.nifRequest} clearNifRequest={s.clearNifRequest} setNifRequest={s.setNifRequest}
                archiveRequest={s.archiveRequest} clearArchiveRequest={s.clearArchiveRequest} setArchiveRequest={s.setArchiveRequest}
                clipRequest={c.clipRequest} clearClipRequest={c.clearClipRequest} lessonRequest={actions.lessonRequest}
                onStartShowMe={tour.startShowMe} onOpenByFormKey={c.openByFormKey}
                onSelectMenu={s.handleSelectMenu} onCloseTab={id => void closeTab(id)}
              />
            </WorkbenchActiveContext.Provider>
          </div>
        ))}
      </main>

      {meta.showRail && (
        <DetailRail
          matrix={rec.openRecord?.matrix ?? null}
          onJump={target => { if (rec.openRecord) { s.ensureTabActive('records'); s.setRailJump({ target, formKey: rec.openRecord.matrix.FormKey }); } }}
          onOpenConflictsTab={() => { s.setRecordTab('conflicts'); s.ensureTabActive('records'); }}
          onOpenRecord={c.openByFormKey}
          onAddToFilter={needle => { search.changeSearch(needle); s.ensureTabActive('records'); s.setTreeMode('files'); }}
        />
      )}

      <div className="shell-chat" style={meta.chatStyle}>
        <div className="chat-resizer" onMouseDown={layout.onChatResizeStart} />
        <ChatPanel />
      </div>

      <StatusBar
        status={s.status} progress={s.progress} recordCount={meta.totalRecords}
        visibleCount={env.recordTypes.reduce((n, t) => n + (Number.isFinite(t.Count) ? t.Count : 0), 0)} selectedCount={Number(Boolean(rec.openRecord))}
        loadOrder={meta.loadOrder} mo2Loaded={meta.mo2Loaded} mo2Stale={meta.mo2Stale}
        mo2StaleConfig={Boolean(env.mo2Status?.staleConfig)} mo2StaleLoadOrder={Boolean(env.mo2Status?.staleLoadOrder)}
        mo2Profile={env.mo2Status?.profile}
      />

      <MainShellModals
        brokenRefsReport={actions.brokenRefsReport} onCloseBrokenRefs={() => actions.setBrokenRefsReport(null)}
        showHelp={s.showHelp} onCloseHelp={() => s.setShowHelp(false)} onOpenTutorial={() => s.handleSelectMenu('tutorial')}
        showFindText={s.showFindText} onCloseFindText={() => s.setShowFindText(false)} onOpenByFormKey={c.openByFormKey}
        showLoadGame={s.showLoadGame} onCloseLoadGame={() => s.setShowLoadGame(false)}
        onLoadVanillaCurrent={() => tour.runGameLoad(env.handleLoadEnv)}
        onBrowseVanillaFolder={() => tour.runGameLoad(env.handleLoadVanillaFolder)}
        onBrowseMo2Folder={() => tour.runGameLoad(env.handleLoadMo2)}
        onLoadDetectedMo2={path => tour.runGameLoad(() => env.handleOpenMo2Path(path))}
        loadedPluginCount={env.plugins.length} mo2Loaded={meta.mo2Loaded} mo2Profile={env.mo2Status?.profile}
        tourStepIndex={tour.tourStepIndex} onTourNext={tour.handleTourNext} onTourBack={tour.handleTourBack}
        onTourSkip={tour.finishTour} onTourGoToStep={idx => { tour.setTourStepIndex(idx); tour.navigateToTourStep(idx); }}
        onTourAction={tour.handleTourAction} onStartTour={tour.startTour} tourSuspended={meta.tourSuspended || welcome.open}
        errorStr={s.errorStr} onClearError={() => s.setErrorStr('')}
        showMe={tour.showMe} onEndShowMe={tour.endShowMe}
        showSettings={s.showSettings} settingsSection={s.settingsSection} updateInfo={startup.updateInfo}
        onCloseSettings={() => { s.setShowSettings(false); s.setSettingsSection(undefined); }}
        onUpdateChecked={info => { startup.setUpdateInfo(info); if (info.updateAvailable) startup.setUpdateDismissed(false); }}
      />

      {welcome.open && <WelcomeDialog onClose={welcome.close} />}
    </div>
  );
}
