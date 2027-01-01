cmake_minimum_required(VERSION 3.25)

project(GitFlux
        VERSION 0.5.0
        DESCRIPTION "Git Flux — Modern local-first desktop Git client"
        LANGUAGES C CXX
)

option(GF_BUILD_DESKTOP "Enable targets depending on Qt 6 (Qt adapters and desktop UI)" OFF)
option(GF_BUILD_TESTING "Build unit and integration tests" ON)
option(GF_BUILD_BENCHMARKS "Build Phase 0 benchmark suites" ON)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Common compilation options for a Git Flux target
function(gf_apply_compiler_warnings target_name)
    target_compile_options(${target_name} PRIVATE
            $<$<CXX_COMPILER_ID:MSVC>:/utf-8 /W4 /permissive- /EHsc>
            $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wall -Wextra -Wpedantic>
    )
    target_compile_definitions(${target_name} PRIVATE
            $<$<PLATFORM_ID:Windows>:WIN32_LEAN_AND_MEAN NOMINMAX UNICODE _UNICODE>
    )
endfunction()

# Helper to automatically copy runtime DLLs (e.g. Qt6Core.dll on Windows)
function(gf_deploy_runtime_dlls target_name)
    if (WIN32 AND GF_BUILD_DESKTOP)
        # Targets without shared-library dependencies expand TARGET_RUNTIME_DLLS to nothing: copying
        # would then be invoked with the destination only and fail, so fall back to a no-op.
        add_custom_command(TARGET ${target_name} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E $<IF:$<BOOL:$<TARGET_RUNTIME_DLLS:${target_name}>>,copy_if_different,true>
                $<$<BOOL:$<TARGET_RUNTIME_DLLS:${target_name}>>:$<TARGET_RUNTIME_DLLS:${target_name}>>
                $<$<BOOL:$<TARGET_RUNTIME_DLLS:${target_name}>>:$<TARGET_FILE_DIR:${target_name}>>
                COMMAND_EXPAND_LISTS
        )
        if (OPENSSL_RUNTIME_DLLS)
            add_custom_command(TARGET ${target_name} POST_BUILD
                    COMMAND ${CMAKE_COMMAND} -E copy_if_different
                    ${OPENSSL_RUNTIME_DLLS}
                    $<TARGET_FILE_DIR:${target_name}>
            )
        endif ()
    endif ()
endfunction()


# ==============================================================================
# 1. CORE (ZERO Qt — ADR-002)
# ==============================================================================
add_library(gf_domain INTERFACE)
target_include_directories(gf_domain INTERFACE
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)

add_library(gf_application STATIC
        src/core/modules/git/bl/git_validation.cpp
        src/core/modules/git/bl/porcelain_status_parser.cpp
        src/core/modules/git/bl/unified_diff_parser.cpp
        src/core/modules/git/bl/git_working_tree_service.cpp
        src/core/modules/git/bl/git_staging_service.cpp
        src/core/modules/git/bl/patch_builder.cpp
        src/core/modules/git/bl/git_diff_service.cpp
        src/core/modules/git/bl/git_branch_service.cpp
        src/core/modules/git/bl/commit_log_parser.cpp
        src/core/modules/git/bl/line_log_parser.cpp
        src/core/modules/git/bl/git_history_service.cpp
        src/core/modules/git/bl/git_remote_merge_service.cpp
        src/core/modules/git/bl/git_clone_service.cpp
        src/core/modules/git/bl/remote_access_diagnostics.cpp
        src/core/modules/git/bl/git_stash_service.cpp
        src/core/modules/git/bl/git_rebase_service.cpp
        src/core/modules/git/bl/conflict_marker_parser.cpp
        src/core/modules/git/bl/git_conflict_service.cpp
        src/core/modules/git/bl/fs_event_classifier.cpp
        src/core/modules/git/bl/fs_event_debouncer.cpp
        src/core/modules/git/bl/git_repository_watcher_service.cpp
        src/core/modules/git/bl/multi_repo_batch_coordinator.cpp
        src/core/modules/tasks/bl/background_task_runner.cpp
        src/core/modules/repositories/bl/repository_service.cpp
        src/core/modules/groups/bl/group_service.cpp
        src/core/modules/workspaces/bl/workspace_service.cpp
        src/core/modules/settings/bl/settings_service.cpp
        src/core/modules/ai/bl/ai_access_policy.cpp
        src/core/modules/ai/bl/commit_style_service.cpp
        src/core/modules/ai/bl/evidence_secret_gate.cpp
        src/core/modules/ai/bl/endpoint_policy.cpp
        src/core/modules/ai/bl/commit_prompt.cpp
        src/core/modules/ai/bl/openai_compatible_protocol.cpp
        src/core/modules/ai/bl/provider_protocol.cpp
        src/core/modules/ai/bl/local_engine_protocol.cpp
        src/core/modules/ai/bl/local_context_planner.cpp
        src/core/modules/ai/bl/local_message_repair.cpp
        src/core/modules/ai/bl/local_engine_catalog.cpp
        src/core/modules/ai/bl/local_commit_generator.cpp
        src/core/modules/ai/bl/commit_proposal_parser.cpp
        src/core/modules/ai/bl/draft_review.cpp
        src/core/modules/ai/bl/selection_explainer.cpp
        src/core/modules/ai/bl/commit_splitter.cpp
        src/core/modules/ai/bl/commit_digest.cpp
        src/core/modules/ai/bl/translation_catalog.cpp
        src/core/modules/ai/bl/commit_message_generator.cpp
        src/core/modules/ai/bl/evidence_diff_parser.cpp
        src/core/modules/ai/bl/evidence_path_policy.cpp
        src/core/modules/ai/bl/evidence_selector.cpp
        src/core/modules/ai/bl/staged_evidence_service.cpp
        src/core/modules/ai/bl/token_estimator.cpp
        src/core/modules/session/bl/session_state_service.cpp
        src/core/modules/layouts/bl/dock_layout_engine.cpp
        src/core/modules/syntax/language_detector.cpp
        src/core/modules/syntax/syntax_highlighter.cpp
        src/core/modules/syntax/syntax_markdown_highlighter.cpp
        src/core/modules/syntax/markdown_parser.cpp
        src/core/modules/syntax/markdown_inline_renderer.cpp
        src/core/modules/syntax/markdown_diff_parser.cpp
        src/core/modules/terminal/bl/ansi_parser.cpp
        src/core/modules/terminal/bl/command_line_tokenizer.cpp
        src/core/modules/terminal/bl/git_catalog_service.cpp
        src/core/modules/terminal/bl/git_completion_engine.cpp
        src/core/modules/terminal/bl/git_completion_helpers.cpp
        src/core/modules/terminal/bl/script_parameter_analyzer.cpp
        src/core/modules/terminal/bl/shell_command_catalog.cpp
        src/core/modules/terminal/bl/terminal_history_policy.cpp
        src/core/modules/plugins/bl/official_plugin_catalog.cpp
        src/core/modules/plugins/bl/plugin_settings_codec.cpp
        src/core/modules/plugins/bl/plugin_manager_service.cpp
        src/core/modules/plugins/bl/python_runtime_resolver.cpp
        src/core/modules/plugins/bl/tokei_json_parser.cpp
        src/core/modules/plugins/bl/tokei_code_stats_adapter.cpp
        src/core/modules/plugins/bl/code_stats_service.cpp
        src/core/modules/plugins/bl/gitleaks_json_parser.cpp
        src/core/modules/plugins/bl/gitleaks_secret_scanner_adapter.cpp
        src/core/modules/plugins/bl/secret_scan_service.cpp
        src/core/modules/plugins/bl/git_cliff_adapter.cpp
        src/core/modules/plugins/bl/changelog_service.cpp
        src/core/modules/plugins/bl/ripgrep_json_parser.cpp
        src/core/modules/plugins/bl/ripgrep_code_search_adapter.cpp
        src/core/modules/plugins/bl/code_search_service.cpp
        src/core/modules/plugins/bl/filter_repo_analysis_parser.cpp
        src/core/modules/plugins/bl/git_filter_repo_adapter.cpp
        src/core/modules/plugins/bl/history_inventory_reader.cpp
        src/core/modules/plugins/bl/gitignore_matcher.cpp
        src/core/modules/plugins/bl/history_cleanup_presets.cpp
        src/core/modules/plugins/bl/history_rewrite_plan.cpp
        src/core/modules/plugins/bl/history_rewrite_safety.cpp
        src/core/modules/plugins/bl/history_rewrite_service.cpp
)
target_include_directories(gf_application PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_link_libraries(gf_application PUBLIC gf_domain)
gf_apply_compiler_warnings(gf_application)

# ==============================================================================
# 2. INFRASTRUCTURE — Persistence (SQLite 3 — Zero-Qt)
# ==============================================================================
add_library(gf_sqlite3 STATIC
        third_party/sqlite/sqlite3.c
)
target_include_directories(gf_sqlite3 PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/third_party/sqlite"
)
target_compile_definitions(gf_sqlite3 PRIVATE
        SQLITE_ENABLE_JSON1
        SQLITE_ENABLE_RTREE
        SQLITE_THREADSAFE=1
)
target_compile_options(gf_sqlite3 PRIVATE
        $<$<C_COMPILER_ID:MSVC>:/w>
        $<$<NOT:$<C_COMPILER_ID:MSVC>>:-w>
)
if (NOT MSVC)
    target_link_libraries(gf_sqlite3 PRIVATE ${CMAKE_DL_LIBS} pthread)
endif ()

if (WIN32 AND NOT DEFINED OPENSSL_ROOT_DIR AND NOT DEFINED ENV{OPENSSL_ROOT_DIR})
    if (EXISTS "$ENV{USERPROFILE}/anaconda3/Library/include/openssl")
        set(OPENSSL_ROOT_DIR "$ENV{USERPROFILE}/anaconda3/Library")
    elseif (EXISTS "C:/Program Files/OpenSSL-Win64")
        set(OPENSSL_ROOT_DIR "C:/Program Files/OpenSSL-Win64")
    elseif (EXISTS "C:/Program Files/OpenSSL")
        set(OPENSSL_ROOT_DIR "C:/Program Files/OpenSSL")
    elseif (EXISTS "C:/OpenSSL-Win64")
        set(OPENSSL_ROOT_DIR "C:/OpenSSL-Win64")
    endif ()
endif ()

find_package(OpenSSL REQUIRED COMPONENTS Crypto)

# On Windows, resolve OpenSSL runtime DLLs so they can be bundled
if (WIN32)
    set(OPENSSL_RUNTIME_DLLS "")
    if (DEFINED OPENSSL_CRYPTO_LIBRARY)
        get_filename_component(_ssl_lib_dir "${OPENSSL_CRYPTO_LIBRARY}" DIRECTORY)
        get_filename_component(_ssl_root "${_ssl_lib_dir}/.." ABSOLUTE)
        file(GLOB _found_ssl_dlls
                "${_ssl_root}/bin/libcrypto*.dll"
                "${_ssl_root}/bin/libssl*.dll"
                "${_ssl_lib_dir}/../bin/libcrypto*.dll"
                "${_ssl_lib_dir}/../bin/libssl*.dll"
                "${_ssl_lib_dir}/libcrypto*.dll"
                "${_ssl_lib_dir}/libssl*.dll"
        )
        if (_found_ssl_dlls)
            list(APPEND OPENSSL_RUNTIME_DLLS ${_found_ssl_dlls})
        endif ()
    endif ()
    if (OPENSSL_ROOT_DIR)
        file(GLOB _root_ssl_dlls
                "${OPENSSL_ROOT_DIR}/bin/libcrypto*.dll"
                "${OPENSSL_ROOT_DIR}/bin/libssl*.dll"
        )
        if (_root_ssl_dlls)
            list(APPEND OPENSSL_RUNTIME_DLLS ${_root_ssl_dlls})
        endif ()
    endif ()
    if (OPENSSL_RUNTIME_DLLS)
        # The same DLL can be reached through differently spelled paths ("Library/bin" vs "Library/lib/../bin"),
        # which REMOVE_DUPLICATES does not detect and makes copy_if_different fail. Keep one file per name.
        set(_ssl_unique_dlls "")
        set(_ssl_seen_names "")
        foreach (_dll IN LISTS OPENSSL_RUNTIME_DLLS)
            file(REAL_PATH "${_dll}" _dll_real)
            get_filename_component(_dll_name "${_dll_real}" NAME)
            if (NOT _dll_name IN_LIST _ssl_seen_names)
                list(APPEND _ssl_seen_names "${_dll_name}")
                list(APPEND _ssl_unique_dlls "${_dll_real}")
            endif ()
        endforeach ()
        set(OPENSSL_RUNTIME_DLLS "${_ssl_unique_dlls}")
        message(STATUS "OpenSSL Windows runtime DLLs detected: ${OPENSSL_RUNTIME_DLLS}")
    endif ()
endif ()

add_library(gf_persistence_sqlite STATIC
        src/infrastructure/persistence/sqlite/connection/sqlite_connection.cpp
        src/infrastructure/persistence/sqlite/connection/sqlite_statement.cpp
        src/infrastructure/persistence/sqlite/migrations/schema_migrator.cpp
        src/infrastructure/persistence/repositories/sqlite_repository_store.cpp
        src/infrastructure/persistence/groups/sqlite_group_store.cpp
        src/infrastructure/persistence/settings/sqlite_settings_store.cpp
        src/infrastructure/persistence/terminal/sqlite_terminal_history_store.cpp
        src/infrastructure/persistence/workspaces/sqlite_workspace_store.cpp
        src/infrastructure/persistence/profiles/sqlite_profile_store.cpp
        src/infrastructure/security/crypto_vault.cpp
        src/infrastructure/git/credentials/system_credential_detector.cpp
)
target_include_directories(gf_persistence_sqlite PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_link_libraries(gf_persistence_sqlite PUBLIC
        gf_domain
        gf_sqlite3
        OpenSSL::Crypto
)
if (WIN32)
    # CryptoVault protects the master key with DPAPI (CryptProtectData)
    target_link_libraries(gf_persistence_sqlite PRIVATE crypt32)
endif ()
gf_apply_compiler_warnings(gf_persistence_sqlite)

# ==============================================================================
# 3. INFRASTRUCTURE — Native OS Process Utils & Adapters
# ==============================================================================
add_library(gf_process_utils STATIC
        src/infrastructure/process/native_process_utils.cpp
)
target_include_directories(gf_process_utils PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
gf_apply_compiler_warnings(gf_process_utils)

add_library(gf_git_cli_native STATIC
        src/infrastructure/git/git_discovery.cpp
        src/infrastructure/git/native/native_git_executor.cpp
        src/infrastructure/git/native/native_git_status_staging_ops.cpp
        src/infrastructure/git/native/native_git_diff_ops.cpp
        src/infrastructure/git/native/native_git_history_ops.cpp
        src/infrastructure/git/native/native_git_branch_ops.cpp
        src/infrastructure/git/native/native_git_remote_ops.cpp
        src/infrastructure/git/native/native_git_stash_rebase_conflict_ops.cpp
        src/infrastructure/git/native/native_git_blob_ops.cpp
)
target_include_directories(gf_git_cli_native PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_link_libraries(gf_git_cli_native PUBLIC gf_application gf_process_utils)
gf_apply_compiler_warnings(gf_git_cli_native)

add_library(gf_watcher_native STATIC
        src/infrastructure/watcher/native_polling_fs_watcher.cpp
)
target_include_directories(gf_watcher_native PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_link_libraries(gf_watcher_native PUBLIC gf_application)
gf_apply_compiler_warnings(gf_watcher_native)

add_library(gf_terminal_native STATIC
        src/infrastructure/terminal/native_terminal_process_runner.cpp
)
target_include_directories(gf_terminal_native PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_link_libraries(gf_terminal_native PUBLIC gf_application gf_process_utils)
gf_apply_compiler_warnings(gf_terminal_native)

add_library(gf_plugins_native STATIC
        src/infrastructure/process/native_external_process_runner.cpp
)
target_include_directories(gf_plugins_native PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_link_libraries(gf_plugins_native PUBLIC gf_application gf_process_utils)
gf_apply_compiler_warnings(gf_plugins_native)

if (GF_BUILD_DESKTOP)
    set(CMAKE_AUTOMOC ON)
    set(CMAKE_AUTORCC ON)

    # The Qt version in .qt-version (CI and release install exactly that one); scripts/linux/install_qt.sh
    # installs it locally, then QT_ROOT_DIR points the presets at it
    find_package(Qt6 6.12 REQUIRED COMPONENTS Core Gui Quick Qml QuickControls2 QuickTemplates2 Network Svg LinguistTools)
    if (GF_BUILD_TESTING)
        find_package(Qt6 6.12 REQUIRED COMPONENTS Test)
    endif ()
    if (COMMAND qt_policy)
        if (QT_KNOWN_POLICY_QTP0001)
            qt_policy(SET QTP0001 NEW)
        endif ()
        if (QT_KNOWN_POLICY_QTP0004)
            qt_policy(SET QTP0004 NEW)
        endif ()
    endif ()

    # MVVM ViewModels and Desktop Composition Root
    add_library(gf_desktop_viewmodels STATIC
            src/desktop/viewmodels/repository_list_model.cpp
            src/desktop/viewmodels/history_path_list_model.cpp
            src/desktop/viewmodels/group_list_model.cpp
            src/desktop/viewmodels/workspace_list_model.cpp
            src/desktop/viewmodels/diff_line_list_model.cpp
            src/desktop/viewmodels/split_diff_list_model.cpp
            src/desktop/viewmodels/hunk_diff_list_model.cpp
            src/desktop/viewmodels/blame_line_list_model.cpp
            src/desktop/viewmodels/diff_rich_preview_builder.cpp
            src/desktop/viewmodels/diff_viewmodel.cpp
            src/desktop/viewmodels/diff_viewmodel_loaders.cpp
            src/desktop/viewmodels/commit_box_viewmodel.cpp
            src/desktop/viewmodels/working_tree_viewmodel.cpp
            src/desktop/viewmodels/branch_list_model.cpp
            src/desktop/viewmodels/commit_graph_layout_engine.cpp
            src/desktop/viewmodels/commit_history_list_model.cpp
            src/desktop/viewmodels/commit_history_queries.cpp
            src/desktop/viewmodels/branch_manager_selection.cpp
            src/desktop/viewmodels/branch_manager_remotes.cpp
            src/desktop/viewmodels/branch_manager_history.cpp
            src/desktop/viewmodels/branch_manager_line_history.cpp
            src/desktop/viewmodels/branch_manager_viewmodel.cpp
            src/desktop/viewmodels/stash_list_model.cpp
            src/desktop/viewmodels/stash_manager_viewmodel.cpp
            src/desktop/viewmodels/conflict_hunk_list_model.cpp
            src/desktop/viewmodels/conflict_resolver_viewmodel.cpp
            src/desktop/viewmodels/workspace_session_viewmodel.cpp
            src/desktop/viewmodels/workspace_session_operations.cpp
            src/desktop/viewmodels/batch_operations_viewmodel.cpp
            src/desktop/viewmodels/home_hub_viewmodel.cpp
            src/desktop/viewmodels/home_hub_clone.cpp
            src/desktop/viewmodels/home_hub_collections.cpp
            src/desktop/viewmodels/home_hub_settings.cpp
            src/desktop/viewmodels/quick_open_viewmodel.cpp
            src/desktop/viewmodels/settings_viewmodel.cpp
            src/desktop/viewmodels/plugins_viewmodel.cpp
            src/desktop/viewmodels/code_stats_path_list_model.cpp
            src/desktop/viewmodels/code_stats_viewmodel.cpp
            src/desktop/viewmodels/ai_evidence_preview_viewmodel.cpp
            src/desktop/viewmodels/ai_provider_viewmodel.cpp
            src/desktop/viewmodels/local_engine_viewmodel.cpp
            src/desktop/services/qt_http_transport.cpp
            src/desktop/services/local_engine_installer.cpp
            src/desktop/services/qt_local_engine_runner.cpp
            src/desktop/services/ai_provider_messages.cpp
            src/desktop/viewmodels/secret_scan_viewmodel.cpp
            src/desktop/viewmodels/history_rewrite_viewmodel.cpp
            src/desktop/viewmodels/changelog_viewmodel.cpp
            src/desktop/viewmodels/code_search_viewmodel.cpp
            src/desktop/viewmodels/session_layout_viewmodel.cpp
            src/desktop/viewmodels/dock_layout_viewmodel.cpp
            src/desktop/viewmodels/dock_layout_preferences.cpp
            src/desktop/viewmodels/layout_sections.cpp
            src/desktop/viewmodels/layout_coordinator.cpp
            src/desktop/services/git_provider_api_client.cpp
            src/desktop/services/plugin_prebuilt_installer.cpp
            src/desktop/services/ssh_connection_probe.cpp
            src/desktop/services/diff_image_provider.cpp
            src/desktop/services/diff_file_inspector.cpp
            src/desktop/services/author_avatar_helper.cpp
            src/desktop/services/remote_avatar_source.cpp
            src/desktop/services/account_avatar_service.cpp
            src/desktop/services/auto_fetch_service.cpp
            src/desktop/services/legacy_settings_importer.cpp
            src/desktop/i18n/language_manager.cpp
            src/desktop/i18n/core_message_catalog.cpp
            src/desktop/i18n/core_message_translator.cpp
            src/desktop/services/desktop_viewmodel_utils.hpp
            src/desktop/viewmodels/remote_repo_list_model.cpp
            src/desktop/viewmodels/git_profiles_viewmodel.cpp
            src/desktop/viewmodels/git_profiles_diagnostics.cpp
            src/desktop/viewmodels/terminal_completion_list_model.cpp
            src/desktop/viewmodels/terminal_completion_pager.cpp
            src/desktop/viewmodels/terminal_output_list_model.cpp
            src/desktop/viewmodels/terminal_session_viewmodel.cpp
            src/desktop/viewmodels/terminal_session_execution.cpp
            src/desktop/viewmodels/terminal_session_history.cpp
            src/desktop/viewmodels/terminal_startup.cpp
            src/desktop/theme/theme_palette.cpp
            src/desktop/theme/flux_icon_provider.cpp
            src/desktop/qml/circular_avatar_mask_item.cpp
            src/desktop/qml/commit_graph_routes_item.cpp
            src/desktop/qml/flux_icon_catalog.cpp
            src/desktop/qml/context_action_registry.cpp
            src/desktop/qml/context_menu_preferences.cpp
            src/desktop/qml/flux_shortcut_catalog.cpp
            src/desktop/qml/native_qml_types.cpp
            src/desktop/qml/ui_utils.cpp
            src/desktop/qml/smooth_scroll_registry.cpp
            src/desktop/bootstrap/app_bootstrap.cpp
    )
    target_include_directories(gf_desktop_viewmodels PUBLIC
            "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )
    target_link_libraries(gf_desktop_viewmodels PUBLIC
            gf_application
            gf_persistence_sqlite
            gf_git_cli_native
            gf_watcher_native
            gf_terminal_native
            gf_plugins_native
            Qt6::Core
            Qt6::Gui
            Qt6::Quick
            Qt6::Qml
            Qt6::QuickControls2
            Qt6::QuickTemplates2
            Qt6::Network
            Qt6::Svg
    )
    gf_apply_compiler_warnings(gf_desktop_viewmodels)

    # Desktop Executable Application (Qt Quick 6)
    set(WINDOWS_RC "")
    if (WIN32)
        set(WINDOWS_RC "${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/git-flux.rc"
                       "${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/git-flux.manifest")
    endif ()
    qt_add_executable(git_flux
            src/desktop/main.cpp
            ${WINDOWS_RC}
    )
    if (WIN32)
        set_target_properties(git_flux PROPERTIES WIN32_EXECUTABLE TRUE)
    endif ()
    target_compile_definitions(git_flux PRIVATE GF_APP_VERSION="${PROJECT_VERSION}")
    # One shared theme object for every view (see src/desktop/ui/qml/themes/Theme.qml)
    set_source_files_properties(src/desktop/ui/qml/themes/Theme.qml PROPERTIES QT_QML_SINGLETON_TYPE TRUE)
    qt_add_qml_module(git_flux
            URI "GitFlux.Desktop"
            VERSION 1.0
            RESOURCE_PREFIX "/qt/qml"
            QML_FILES
            src/desktop/ui/qml/main.qml
            src/desktop/ui/qml/themes/FluxTheme.qml
            src/desktop/ui/qml/themes/Theme.qml
            src/desktop/ui/qml/views/HomeHubView.qml
            src/desktop/ui/qml/views/HomeHubColumnCard.qml
            src/desktop/ui/qml/views/MultiGroupDots.qml
            src/desktop/ui/qml/views/HomeTopBar.qml
            src/desktop/ui/qml/views/RepoCardDelegate.qml
            src/desktop/ui/qml/views/GroupCardDelegate.qml
            src/desktop/ui/qml/views/WorkspaceCardDelegate.qml
            src/desktop/ui/qml/views/HubCardIconButton.qml
            src/desktop/ui/qml/views/HubCardShell.qml
            src/desktop/ui/qml/views/HomeHubDialogs.qml
            src/desktop/ui/qml/views/QuickOpenModal.qml
            src/desktop/ui/qml/views/QuickOpenGroupRow.qml
            src/desktop/ui/qml/views/QuickOpenRepoRow.qml
            src/desktop/ui/qml/views/WorkspaceSessionView.qml
            src/desktop/ui/qml/views/SessionTabBar.qml
            src/desktop/ui/qml/views/DiffViewerPanel.qml
            src/desktop/ui/qml/views/DiffOverviewScrollBar.qml
            src/desktop/ui/qml/views/DiffCodeText.qml
            src/desktop/ui/qml/views/DiffHScrollBar.qml
            src/desktop/ui/qml/views/DiffHunkExpandActions.qml
            src/desktop/ui/qml/views/DiffHunkExplainButton.qml
            src/desktop/ui/qml/views/DiffHunkStageActions.qml
            src/desktop/ui/qml/views/DiffSelectableRow.qml
            src/desktop/ui/qml/views/DiffListSelectionMouseArea.qml
            src/desktop/ui/qml/views/DiffToolbar.qml
            src/desktop/ui/qml/views/DiffInlineView.qml
            src/desktop/ui/qml/views/DiffSplitView.qml
            src/desktop/ui/qml/views/DiffHunkView.qml
            src/desktop/ui/qml/views/DiffBlameView.qml
            src/desktop/ui/qml/views/MarkdownPreviewView.qml
            src/desktop/ui/qml/views/MarkdownBlockDelegate.qml
            src/desktop/ui/qml/views/MarkdownToolbar.qml
            src/desktop/ui/qml/views/MarkdownTocSidebar.qml
            src/desktop/ui/qml/views/RichFilePreviewView.qml
            src/desktop/ui/qml/views/RichPreviewPillButton.qml
            src/desktop/ui/qml/views/ImageDiffPreview.qml
            src/desktop/ui/qml/views/ArchiveDiffView.qml
            src/desktop/ui/qml/views/BinaryMetadataView.qml
            src/desktop/ui/qml/views/HexDiffView.qml
            src/desktop/ui/qml/views/BranchSwitcherDropdown.qml
            src/desktop/ui/qml/views/BranchManagerModal.qml
            src/desktop/ui/qml/views/CreateBranchModal.qml
            src/desktop/ui/qml/views/StashManagerModal.qml
            src/desktop/ui/qml/views/ConflictResolverModal.qml
            src/desktop/ui/qml/views/CommitHistoryPanel.qml
            src/desktop/ui/qml/views/FluxDockDropOverlay.qml
            src/desktop/ui/qml/views/FluxDockGrip.qml
            src/desktop/ui/qml/views/FluxDockHost.qml
            src/desktop/ui/qml/views/FluxContextMenu.qml
            src/desktop/ui/qml/views/FluxDockMenu.qml
            src/desktop/ui/qml/views/FluxDockOptions.qml
            src/desktop/ui/qml/views/FluxDockDiagram.qml
            src/desktop/ui/qml/views/FluxDockPresetsDialog.qml
            src/desktop/ui/qml/views/FluxDockSplitter.qml
            src/desktop/ui/qml/views/CommitDiffViewerPane.qml
            src/desktop/ui/qml/views/CommitDragGhostOverlay.qml
            src/desktop/ui/qml/views/CommitFilesPane.qml
            src/desktop/ui/qml/views/WipSectionCard.qml
            src/desktop/ui/qml/views/WipCommitBox.qml
            src/desktop/ui/qml/views/AiEvidencePreviewModal.qml
            src/desktop/ui/qml/views/CommitGraphTable.qml
            src/desktop/ui/qml/views/CommitGraphSearchHeader.qml
            src/desktop/ui/qml/views/CommitGraphColumnHeader.qml
            src/desktop/ui/qml/views/CommitGraphRowDelegate.qml
            src/desktop/ui/qml/views/CommitGraphRefCell.qml
            src/desktop/ui/qml/views/CommitGraphLaneCell.qml
            src/desktop/ui/qml/views/CommitInspectorPane.qml
            src/desktop/ui/qml/views/CommitBrowserFilters.qml
            src/desktop/ui/qml/views/CommitStagingPane.qml
            src/desktop/ui/qml/views/FluxDockOperations.qml
            src/desktop/ui/qml/views/CommitMultiSelectBanner.qml
            src/desktop/ui/qml/views/OperationToast.qml
            src/desktop/ui/qml/views/CommitSingleHeader.qml
            src/desktop/ui/qml/views/CommitFileFilterToolbar.qml
            src/desktop/ui/qml/views/CommitMultiGroupsView.qml
            src/desktop/ui/qml/views/CommitWipFilesSplitPane.qml
            src/desktop/ui/qml/views/CommitGraphMenus.qml
            src/desktop/ui/qml/views/FileHistoryModal.qml
            src/desktop/ui/qml/views/FluxScrollBar.qml
            src/desktop/ui/qml/views/FluxMenu.qml
            src/desktop/ui/qml/views/FluxMenuItem.qml
            src/desktop/ui/qml/views/FluxMenuSeparator.qml
            src/desktop/ui/qml/views/FluxCheckBox.qml
            src/desktop/ui/qml/views/FluxModalBackground.qml
            src/desktop/ui/qml/views/FluxModalHeader.qml
            src/desktop/ui/qml/views/FluxModalFooter.qml
            src/desktop/ui/qml/views/FluxConfirmDialog.qml
            src/desktop/ui/qml/views/FluxTextField.qml
            src/desktop/ui/qml/views/FluxAvatarBadge.qml
            src/desktop/ui/qml/views/FluxSplitButton.qml
            src/desktop/ui/qml/views/FluxColorSwatchRow.qml
            src/desktop/ui/qml/views/DiffHorizontalWheelHandler.qml
            src/desktop/ui/qml/views/FluxActionButton.qml
            src/desktop/ui/qml/views/FluxComboBox.qml
            src/desktop/ui/qml/views/FluxIconButton.qml
            src/desktop/ui/qml/views/FluxSegmentedControl.qml
            src/desktop/ui/qml/views/SettingsModal.qml
            src/desktop/ui/qml/views/SettingsContextMenusPage.qml
            src/desktop/ui/qml/views/SettingsNavItem.qml
            src/desktop/ui/qml/views/SettingsSection.qml
            src/desktop/ui/qml/views/SettingsRow.qml
            src/desktop/ui/qml/views/SettingsAiPage.qml
            src/desktop/ui/qml/views/SettingsGeneralPage.qml
            src/desktop/ui/qml/views/SettingsAppearancePage.qml
            src/desktop/ui/qml/views/SettingsCommitsPage.qml
            src/desktop/ui/qml/views/SettingsTerminalPage.qml
            src/desktop/ui/qml/views/SettingsShortcutsPage.qml
            src/desktop/ui/qml/views/SettingsPluginsPage.qml
            src/desktop/ui/qml/views/CodeStatsModal.qml
            src/desktop/ui/qml/views/SecretScanModal.qml
            src/desktop/ui/qml/views/HistoryRewriteModal.qml
            src/desktop/ui/qml/views/ChangelogModal.qml
            src/desktop/ui/qml/views/CodeSearchModal.qml
            src/desktop/ui/qml/views/FluxKeyChip.qml
            src/desktop/ui/qml/views/FluxKeyRecorder.qml
            src/desktop/ui/qml/views/ShortcutCheatSheet.qml
            src/desktop/ui/qml/views/FluxBranchOpWatcher.qml
            src/desktop/ui/qml/views/SmoothWheelScroller.qml
            src/desktop/ui/qml/views/FluxUiUtils.js
            src/desktop/ui/qml/views/FluxIcon.qml
            src/desktop/ui/qml/views/FluxIconDuoImage.qml
            src/desktop/ui/qml/views/FluxClipboard.qml
            src/desktop/ui/qml/views/CloneRepositoryModal.qml
            src/desktop/ui/qml/views/CloneProviderHeaderCard.qml
            src/desktop/ui/qml/views/CloneStatusSection.qml
            src/desktop/ui/qml/views/RemoteAccessGuide.qml
            src/desktop/ui/qml/views/CustomServerPopup.qml
            src/desktop/ui/qml/views/ProviderSidebar.qml
            src/desktop/ui/qml/views/TokenConfigCard.qml
            src/desktop/ui/qml/views/RemoteRepoPicker.qml
            src/desktop/ui/qml/views/BatchProgressModal.qml
            src/desktop/ui/qml/views/PullRequestModal.qml
            src/desktop/ui/qml/views/CreateTagModal.qml
            src/desktop/ui/qml/views/CreateWorktreeModal.qml
            src/desktop/ui/qml/views/EditCommitMessageModal.qml
            src/desktop/ui/qml/views/ForcePushConfirmModal.qml
            src/desktop/ui/qml/views/TerminalCompletionPopup.qml
            src/desktop/ui/qml/views/TerminalHistorySearchPopup.qml
            src/desktop/ui/qml/views/TerminalTextPane.qml
            src/desktop/ui/qml/views/TerminalTabDialogs.qml
            src/desktop/ui/qml/views/TerminalTabMenus.qml
            src/desktop/ui/qml/views/TerminalTabBar.qml
            src/desktop/ui/qml/views/TerminalHeaderBar.qml
            src/desktop/ui/qml/views/TerminalPagerFooter.qml
            src/desktop/ui/qml/views/TerminalPromptBar.qml
            src/desktop/ui/qml/views/TerminalDockPanel.qml
            RESOURCES
            # qmldir of the themes folder (relative `import "../themes"`): declares the Theme singleton
            src/desktop/ui/qml/themes/qmldir
            assets/logo.png
            assets/icons/providers/github.png
            assets/icons/providers/bitbucket.png
            assets/icons/providers/gitlab.png
            assets/icons/providers/gitea.png
            assets/icons/providers/forgejo.png
            assets/icons/providers/codeberg.png
            assets/icons/providers/server.png
            assets/icons/providers/url.png
            # UI icons: Lucide v0.460.0 (ISC, see src/desktop/ui/qml/icons/LICENSE-lucide.txt)
            src/desktop/ui/qml/icons/lucide-icons.ttf
            src/desktop/ui/qml/icons/a-arrow-down.svg
            src/desktop/ui/qml/icons/a-arrow-up.svg
            src/desktop/ui/qml/icons/archive-restore.svg
            src/desktop/ui/qml/icons/arrow-down-to-line.svg
            src/desktop/ui/qml/icons/arrow-down.svg
            src/desktop/ui/qml/icons/arrow-left-right.svg
            src/desktop/ui/qml/icons/arrow-left.svg
            src/desktop/ui/qml/icons/arrow-right-left.svg
            src/desktop/ui/qml/icons/arrow-right.svg
            src/desktop/ui/qml/icons/arrow-up-down.svg
            src/desktop/ui/qml/icons/arrow-up-from-line.svg
            src/desktop/ui/qml/icons/arrow-up-to-line.svg
            src/desktop/ui/qml/icons/arrow-up.svg
            src/desktop/ui/qml/icons/binary.svg
            src/desktop/ui/qml/icons/braces.svg
            src/desktop/ui/qml/icons/briefcase.svg
            src/desktop/ui/qml/icons/check.svg
            src/desktop/ui/qml/icons/cherry.svg
            src/desktop/ui/qml/icons/chevron-down.svg
            src/desktop/ui/qml/icons/chevron-left.svg
            src/desktop/ui/qml/icons/chevron-right.svg
            src/desktop/ui/qml/icons/chevron-up.svg
            src/desktop/ui/qml/icons/circle-alert.svg
            src/desktop/ui/qml/icons/circle-check.svg
            src/desktop/ui/qml/icons/circle-dot.svg
            src/desktop/ui/qml/icons/circle-x.svg
            src/desktop/ui/qml/icons/circle.svg
            src/desktop/ui/qml/icons/clipboard-paste.svg
            src/desktop/ui/qml/icons/cloud-download.svg
            src/desktop/ui/qml/icons/cloud.svg
            src/desktop/ui/qml/icons/code-xml.svg
            src/desktop/ui/qml/icons/columns-2.svg
            src/desktop/ui/qml/icons/container.svg
            src/desktop/ui/qml/icons/copy.svg
            src/desktop/ui/qml/icons/database.svg
            src/desktop/ui/qml/icons/delete.svg
            src/desktop/ui/qml/icons/download.svg
            src/desktop/ui/qml/icons/eraser.svg
            src/desktop/ui/qml/icons/external-link.svg
            src/desktop/ui/qml/icons/eye-off.svg
            src/desktop/ui/qml/icons/eye.svg
            src/desktop/ui/qml/icons/fast-forward.svg
            src/desktop/ui/qml/icons/file-archive.svg
            src/desktop/ui/qml/icons/file-audio.svg
            src/desktop/ui/qml/icons/file-code-2.svg
            src/desktop/ui/qml/icons/file-code.svg
            src/desktop/ui/qml/icons/file-cog.svg
            src/desktop/ui/qml/icons/file-image.svg
            src/desktop/ui/qml/icons/file-json.svg
            src/desktop/ui/qml/icons/file-minus.svg
            src/desktop/ui/qml/icons/file-pen.svg
            src/desktop/ui/qml/icons/file-plus.svg
            src/desktop/ui/qml/icons/file-terminal.svg
            src/desktop/ui/qml/icons/file-text.svg
            src/desktop/ui/qml/icons/file-type.svg
            src/desktop/ui/qml/icons/file-video.svg
            src/desktop/ui/qml/icons/file.svg
            src/desktop/ui/qml/icons/flame.svg
            src/desktop/ui/qml/icons/folder-git-2.svg
            src/desktop/ui/qml/icons/folder-open.svg
            src/desktop/ui/qml/icons/folder-search.svg
            src/desktop/ui/qml/icons/folder-tree.svg
            src/desktop/ui/qml/icons/folder-x.svg
            src/desktop/ui/qml/icons/folder.svg
            src/desktop/ui/qml/icons/folders.svg
            src/desktop/ui/qml/icons/git-branch-plus.svg
            src/desktop/ui/qml/icons/git-branch.svg
            src/desktop/ui/qml/icons/git-commit-horizontal.svg
            src/desktop/ui/qml/icons/git-compare-arrows.svg
            src/desktop/ui/qml/icons/git-merge.svg
            src/desktop/ui/qml/icons/git-pull-request.svg
            src/desktop/ui/qml/icons/globe.svg
            src/desktop/ui/qml/icons/grid-2x2.svg
            src/desktop/ui/qml/icons/grip-vertical.svg
            src/desktop/ui/qml/icons/history.svg
            src/desktop/ui/qml/icons/inbox.svg
            src/desktop/ui/qml/icons/info.svg
            src/desktop/ui/qml/icons/key-round.svg
            src/desktop/ui/qml/icons/lightbulb.svg
            src/desktop/ui/qml/icons/link.svg
            src/desktop/ui/qml/icons/list-tree.svg
            src/desktop/ui/qml/icons/list.svg
            src/desktop/ui/qml/icons/loader-circle.svg
            src/desktop/ui/qml/icons/lock.svg
            src/desktop/ui/qml/icons/log-in.svg
            src/desktop/ui/qml/icons/map-pin.svg
            src/desktop/ui/qml/icons/maximize-2.svg
            src/desktop/ui/qml/icons/minimize-2.svg
            src/desktop/ui/qml/icons/minus.svg
            src/desktop/ui/qml/icons/monitor.svg
            src/desktop/ui/qml/icons/mouse-pointer-click.svg
            src/desktop/ui/qml/icons/move-horizontal.svg
            src/desktop/ui/qml/icons/package-open.svg
            src/desktop/ui/qml/icons/package.svg
            src/desktop/ui/qml/icons/palette.svg
            src/desktop/ui/qml/icons/pencil.svg
            src/desktop/ui/qml/icons/play.svg
            src/desktop/ui/qml/icons/plus.svg
            src/desktop/ui/qml/icons/refresh-cw.svg
            src/desktop/ui/qml/icons/rotate-ccw.svg
            src/desktop/ui/qml/icons/rows-3.svg
            src/desktop/ui/qml/icons/save.svg
            src/desktop/ui/qml/icons/search.svg
            src/desktop/ui/qml/icons/settings.svg
            src/desktop/ui/qml/icons/skip-forward.svg
            src/desktop/ui/qml/icons/square-check-big.svg
            src/desktop/ui/qml/icons/square-split-vertical.svg
            src/desktop/ui/qml/icons/square-terminal.svg
            src/desktop/ui/qml/icons/square.svg
            src/desktop/ui/qml/icons/star.svg
            src/desktop/ui/qml/icons/swords.svg
            src/desktop/ui/qml/icons/tag.svg
            src/desktop/ui/qml/icons/target.svg
            src/desktop/ui/qml/icons/terminal.svg
            src/desktop/ui/qml/icons/trash-2.svg
            src/desktop/ui/qml/icons/triangle-alert.svg
            src/desktop/ui/qml/icons/undo-2.svg
            src/desktop/ui/qml/icons/unfold-vertical.svg
            src/desktop/ui/qml/icons/upload.svg
            src/desktop/ui/qml/icons/user-round.svg
            src/desktop/ui/qml/icons/workflow.svg
            src/desktop/ui/qml/icons/wrap-text.svg
            src/desktop/ui/qml/icons/x.svg
            src/desktop/ui/qml/icons/zap.svg
            src/desktop/ui/qml/icons/zoom-in.svg
            src/desktop/ui/qml/icons/zoom-out.svg
    )
    if (QT_SKIP_AUTO_QML_PLUGIN_INCLUSION)
        set_target_properties(git_flux PROPERTIES QT_QML_MODULE_NO_IMPORT_SCAN ON)
    endif ()
    target_include_directories(git_flux PRIVATE
            "${CMAKE_CURRENT_SOURCE_DIR}/src"
    )
    target_link_libraries(git_flux PRIVATE
            gf_desktop_viewmodels
            Qt6::Core
            Qt6::Gui
            Qt6::Quick
            Qt6::Qml
            Qt6::QuickControls2
            Qt6::QuickTemplates2
            Qt6::Network
    )
    gf_apply_compiler_warnings(git_flux)
    # MSVC ignores /external:W0 for backend warning C4702 emitted in Qt 6.6
    # headers when compiling qmlcachegen-generated units with optimizations.
    target_compile_options(git_flux PRIVATE
            $<$<CXX_COMPILER_ID:MSVC>:/wd4702>
    )
    # Translations: English is the source language (no .ts needed); Italian is embedded as :/i18n/git_flux_it.qm.
    # Run the `update_translations` target to refresh the .ts files after changing qsTr()/tr() strings.
    # lupdate scans the C++ of the application and of its ViewModels/services (library gf_desktop_viewmodels),
    # each with its target's include paths: without them it cannot find a class's header and files the
    # class's strings under its bare name instead of gf::desktop::Name, the context tr() uses at runtime.
    # SOURCE_TARGETS also keeps it off the other targets (tests, Catch2...). The QML files are listed apart.
    file(GLOB_RECURSE GF_TR_QML_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/desktop/ui/qml/*.qml")
    qt_add_translations(git_flux
            TS_FILES src/desktop/translations/git_flux_it.ts
            SOURCE_TARGETS git_flux gf_desktop_viewmodels
            SOURCES ${GF_TR_QML_SOURCES}
    )

    gf_deploy_runtime_dlls(git_flux)

    # Installation rules
    include(GNUInstallDirs)
    install(TARGETS git_flux
            BUNDLE DESTINATION .
            RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    )

    if (UNIX AND NOT APPLE)
        install(FILES packaging/linux/git-flux.desktop
                DESTINATION ${CMAKE_INSTALL_DATADIR}/applications
        )
        # The icon theme only takes the standard sizes (assets/logo.png is 500x500)
        foreach (gf_icon_size IN ITEMS 256 512)
            install(FILES packaging/linux/icons/git-flux-${gf_icon_size}.png
                    DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${gf_icon_size}x${gf_icon_size}/apps
                    RENAME git-flux.png
            )
        endforeach ()
        install(FILES assets/logo.png
                DESTINATION ${CMAKE_INSTALL_DATADIR}/pixmaps
                RENAME git-flux.png
        )
        install(FILES packaging/linux/com.gitflux.GitFlux.metainfo.xml
                DESTINATION ${CMAKE_INSTALL_DATADIR}/metainfo
                OPTIONAL
        )
    endif ()
endif ()

# ==============================================================================
# 4. TOOLS — Deterministic Synthetic Git Fixture Generator
# ==============================================================================
add_library(gf_fixture_gen_lib STATIC
        tools/fixture_gen/fixture_generator.cpp
)
target_include_directories(gf_fixture_gen_lib PUBLIC
        "${CMAKE_CURRENT_SOURCE_DIR}/tools/fixture_gen"
        "${CMAKE_CURRENT_SOURCE_DIR}/src"
)
target_link_libraries(gf_fixture_gen_lib PUBLIC gf_git_cli_native)
gf_apply_compiler_warnings(gf_fixture_gen_lib)

add_executable(gf_fixture_gen
        tools/fixture_gen/main.cpp
)
target_link_libraries(gf_fixture_gen PRIVATE gf_fixture_gen_lib)
gf_apply_compiler_warnings(gf_fixture_gen)

# Evidence packs of the Phase 7 engine, for scripts/benchmarks/ai/engine_harness.py
add_executable(gf_ai_evidence
        tools/ai_evidence/main.cpp
)
target_link_libraries(gf_ai_evidence PRIVATE gf_git_cli_native)
gf_apply_compiler_warnings(gf_ai_evidence)


# ==============================================================================
# 5. TESTS & BENCHMARKS (Catch2 v3)
# ==============================================================================
if (GF_BUILD_TESTING OR GF_BUILD_BENCHMARKS)
    include(CTest)
    find_package(Catch2 3 CONFIG QUIET)
    if (NOT Catch2_FOUND)
        include(FetchContent)
        message(STATUS "Catch2 v3 not found on system: fetching via FetchContent...")
        FetchContent_Declare(
                Catch2
                GIT_REPOSITORY https://github.com/catchorg/Catch2.git
                GIT_TAG v3.7.1
                GIT_SHALLOW TRUE
        )
        FetchContent_MakeAvailable(Catch2)
        list(APPEND CMAKE_MODULE_PATH "${catch2_SOURCE_DIR}/extras")
    else ()
        # Catch2's package installs Catch.cmake (catch_discover_tests) next to its config file
        list(APPEND CMAKE_MODULE_PATH "${Catch2_DIR}")
    endif ()
endif ()

if (GF_BUILD_TESTING)
    # Core Unit Tests (always ZERO Qt even if GF_BUILD_DESKTOP=ON)
    add_executable(gf_unit_tests
            tests/unit/core_git_unit_tests.cpp
            tests/unit/domain_entities_unit_tests.cpp
            tests/unit/services_unit_tests.cpp
            tests/unit/working_tree_unit_tests.cpp
            tests/unit/staging_unit_tests.cpp
            tests/unit/diff_unit_tests.cpp
            tests/unit/branch_unit_tests.cpp
            tests/unit/history_unit_tests.cpp
            tests/unit/line_log_parser_unit_tests.cpp
            tests/unit/remote_merge_unit_tests.cpp
            tests/unit/clone_unit_tests.cpp
            tests/unit/stash_unit_tests.cpp
            tests/unit/rebase_unit_tests.cpp
            tests/unit/conflict_unit_tests.cpp
            tests/unit/fs_watcher_unit_tests.cpp
            tests/unit/task_runner_unit_tests.cpp
            tests/unit/batch_coordinator_unit_tests.cpp
            tests/unit/syntax_highlighter_unit_tests.cpp
            tests/unit/crypto_and_profiles_unit_tests.cpp
            tests/unit/terminal_unit_tests.cpp
            tests/unit/terminal_history_policy_unit_tests.cpp
            tests/unit/settings_unit_tests.cpp
            tests/unit/settings_service_unit_tests.cpp
            tests/unit/ai_access_policy_unit_tests.cpp
            tests/unit/ai_evidence_unit_tests.cpp
            tests/unit/ai_style_privacy_unit_tests.cpp
            tests/unit/ai_provider_unit_tests.cpp
            tests/unit/ai_native_providers_unit_tests.cpp
            tests/unit/ai_local_engine_unit_tests.cpp
            tests/unit/ai_draft_review_unit_tests.cpp
            tests/unit/ai_selection_explainer_unit_tests.cpp
            tests/unit/ai_commit_split_unit_tests.cpp
            tests/unit/ai_digest_unit_tests.cpp
            tests/unit/ai_local_catalog_unit_tests.cpp
            tests/unit/session_state_service_unit_tests.cpp
            tests/unit/dock_layout_unit_tests.cpp
            tests/unit/plugins_core_unit_tests.cpp
            tests/unit/plugins_script_runtime_unit_tests.cpp
            tests/unit/history_rewrite_core_unit_tests.cpp
            tests/unit/history_cleanup_core_unit_tests.cpp
            tests/unit/packaging_version_unit_tests.cpp
    )
    target_link_libraries(gf_unit_tests PRIVATE
            gf_git_cli_native
            gf_watcher_native
            gf_terminal_native
            gf_persistence_sqlite
            Catch2::Catch2WithMain
    )
    gf_apply_compiler_warnings(gf_unit_tests)
    add_test(NAME gf_unit_tests COMMAND gf_unit_tests)

    # Integration Tests (real Git on temporary repos + SQLite persistence)
    add_executable(gf_integration_tests
            tests/integration/suite_a_git_integration_tests.cpp
            tests/integration/sqlite_stores_integration_tests.cpp
            tests/integration/sqlite_settings_store_integration_tests.cpp
            tests/integration/sqlite_terminal_history_store_integration_tests.cpp
            tests/integration/working_tree_integration_tests.cpp
            tests/integration/staging_integration_tests.cpp
            tests/integration/ai_evidence_integration_tests.cpp
            tests/integration/diff_integration_tests.cpp
            tests/integration/branch_integration_tests.cpp
            tests/integration/history_integration_tests.cpp
            tests/integration/remote_merge_integration_tests.cpp
            tests/integration/stash_integration_tests.cpp
            tests/integration/rebase_integration_tests.cpp
            tests/integration/conflict_integration_tests.cpp
            tests/integration/fs_watcher_integration_tests.cpp
            tests/integration/batch_coordinator_integration_tests.cpp
            tests/integration/terminal_integration_tests.cpp
            tests/integration/plugins_infra_integration_tests.cpp
            tests/integration/history_rewrite_integration_tests.cpp
    )
    target_link_libraries(gf_integration_tests PRIVATE
            gf_git_cli_native
            gf_watcher_native
            gf_terminal_native
            gf_plugins_native
            gf_persistence_sqlite
            gf_fixture_gen_lib
            Catch2::Catch2WithMain
    )
    if (GF_BUILD_DESKTOP)
        gf_deploy_runtime_dlls(gf_integration_tests)

        # MVVM Unit Tests (ViewModels & Models with Catch2 + QSignalSpy)
        add_executable(gf_viewmodels_tests
                tests/unit/list_models_unit_tests.cpp
                tests/unit/branch_commit_history_models_unit_tests.cpp
                tests/unit/remote_avatar_source_unit_tests.cpp
                tests/unit/home_hub_viewmodel_unit_tests.cpp
                tests/unit/quick_open_viewmodel_unit_tests.cpp
                tests/unit/working_tree_commit_box_unit_tests.cpp
                tests/unit/workspace_session_viewmodel_unit_tests.cpp
                tests/unit/session_restore_unit_tests.cpp
                tests/unit/branch_manager_async_unit_tests.cpp
                tests/unit/edit_commit_message_modal_unit_tests.cpp
                tests/unit/qml_viewmodel_api_unit_tests.cpp
                tests/unit/diff_split_single_side_unit_tests.cpp
                tests/unit/flux_icons_unit_tests.cpp
                tests/unit/flux_shortcuts_unit_tests.cpp
                tests/unit/remote_access_guide_qml_unit_tests.cpp
                tests/unit/i18n_sources_unit_tests.cpp
                tests/unit/session_tab_bar_qml_unit_tests.cpp
                tests/unit/flux_icon_provider_unit_tests.cpp
                tests/unit/ui_utils_unit_tests.cpp
                tests/unit/branch_manager_operations_unit_tests.cpp
                tests/unit/stash_manager_viewmodel_unit_tests.cpp
                tests/unit/conflict_resolver_viewmodel_unit_tests.cpp
                tests/unit/batch_operations_viewmodel_unit_tests.cpp
                tests/unit/auto_fetch_service_unit_tests.cpp
                tests/unit/diff_viewmodel_unit_tests.cpp
                tests/unit/diff_preview_unit_tests.cpp
                tests/unit/git_profiles_viewmodel_unit_tests.cpp
                tests/unit/flux_ui_kit_qml_unit_tests.cpp
                tests/unit/support/qt_app_cleanup_listener.cpp
                tests/unit/terminal_session_viewmodel_unit_tests.cpp
                tests/unit/terminal_history_viewmodel_unit_tests.cpp
                tests/unit/terminal_preferences_unit_tests.cpp
                tests/unit/terminal_dock_input_unit_tests.cpp
                tests/unit/terminal_dock_tabs_unit_tests.cpp
                tests/unit/terminal_dock_feedback_unit_tests.cpp
                tests/unit/theme_manager_unit_tests.cpp
                tests/unit/legacy_settings_importer_unit_tests.cpp
                tests/unit/settings_viewmodel_unit_tests.cpp
                tests/unit/ai_evidence_preview_viewmodel_tests.cpp
                tests/unit/ai_provider_desktop_tests.cpp
                tests/unit/ai_local_installer_desktop_tests.cpp
                tests/unit/ai_local_runner_desktop_tests.cpp
                tests/unit/plugins_viewmodel_unit_tests.cpp
                tests/unit/history_rewrite_viewmodel_unit_tests.cpp
                tests/unit/home_hub_settings_unit_tests.cpp
                tests/unit/language_manager_unit_tests.cpp
                tests/unit/translations_catalog_unit_tests.cpp
                tests/unit/core_message_translator_unit_tests.cpp
                tests/unit/settings_qml_unit_tests.cpp
                tests/unit/commit_history_escape_qml_tests.cpp
                tests/unit/dock_layout_qml_tests.cpp
                tests/unit/context_action_registry_tests.cpp
                tests/unit/workspace_customization_integration_tests.cpp
                tests/unit/layout_sections_tests.cpp
                tests/unit/commit_history_line_history_qml_tests.cpp
                tests/unit/manager_modals_qml_tests.cpp
                tests/unit/theme_contrast_qml_tests.cpp
        )
        target_link_libraries(gf_viewmodels_tests PRIVATE
                gf_desktop_viewmodels
                Qt6::Test
                Catch2::Catch2WithMain
        )
        gf_apply_compiler_warnings(gf_viewmodels_tests)
        gf_deploy_runtime_dlls(gf_viewmodels_tests)
        add_dependencies(gf_viewmodels_tests GitFlux_lrelease)
        target_compile_definitions(gf_viewmodels_tests PRIVATE GF_TEST_TRANSLATIONS_DIR="${CMAKE_CURRENT_BINARY_DIR}")
        add_test(NAME "viewmodels: Workspace customization HiDPI"
                COMMAND gf_viewmodels_tests "Workspace customization supports a large graph*")
        set_tests_properties("viewmodels: Workspace customization HiDPI" PROPERTIES
                ENVIRONMENT "QT_QPA_PLATFORM=offscreen;QT_SCALE_FACTOR=1.5"
                LABELS "phase6"
        )
        # One process per test case: QML engines in one process share components compiled by earlier
        # (destroyed) engines, and on Qt 6.7 their `as <CompositeType>` casts then fail in later engines
        # (DiffListSelectionMouseArea, SettingsShortcutsPage...), so a QML test broke or passed depending on
        # which tests Catch2's random order ran before it. The app has a single engine and is not affected.
        # PRE_TEST lists the tests when ctest runs, so the build never has to start the executable.
        include(Catch)
        catch_discover_tests(gf_viewmodels_tests
                TEST_PREFIX "viewmodels: "
                DISCOVERY_MODE PRE_TEST
                DISCOVERY_TIMEOUT 120
        )
    endif ()
    gf_apply_compiler_warnings(gf_integration_tests)
    add_test(NAME gf_integration_tests COMMAND gf_integration_tests)
endif ()

if (GF_BUILD_BENCHMARKS)
    add_executable(gf_bench_suite_a
            tests/performance/suite_a_git_bench.cpp
    )
    target_link_libraries(gf_bench_suite_a PRIVATE
            gf_git_cli_native
            gf_fixture_gen_lib
            Catch2::Catch2WithMain
    )
    if (GF_BUILD_DESKTOP)
        gf_deploy_runtime_dlls(gf_bench_suite_a)
    endif ()
    gf_apply_compiler_warnings(gf_bench_suite_a)

    if (GF_BUILD_DESKTOP)
        # UI icon benchmark (one scenario per process, see tests/performance/ui_icon_bench.cpp)
        add_executable(gf_bench_ui_icons
                tests/performance/ui_icon_bench.cpp
        )
        target_link_libraries(gf_bench_ui_icons PRIVATE
                gf_desktop_viewmodels
        )
        gf_deploy_runtime_dlls(gf_bench_ui_icons)
        gf_apply_compiler_warnings(gf_bench_ui_icons)
    endif ()
endif ()

# ==============================================================================
# 6. PACKAGING & DISTRIBUTION (CPack: NSIS, ZIP, DragNDrop; Linux packages: scripts/package)
# ==============================================================================
if (GF_BUILD_DESKTOP)
    include(GNUInstallDirs)

    set(CPACK_PACKAGE_NAME "git-flux")
    set(CPACK_PACKAGE_VENDOR "GitFlux")
    set(CPACK_PACKAGE_CONTACT "GitFlux Team <support@gitflux.org>")
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Git Flux — Modern local-first desktop Git client")
    set(CPACK_PACKAGE_HOMEPAGE_URL "https://github.com/dokjolly/GitFlux")
    set(CPACK_PACKAGE_VERSION_MAJOR ${PROJECT_VERSION_MAJOR})
    set(CPACK_PACKAGE_VERSION_MINOR ${PROJECT_VERSION_MINOR})
    set(CPACK_PACKAGE_VERSION_PATCH ${PROJECT_VERSION_PATCH})
    set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")
    set(CPACK_PACKAGE_FILE_NAME "${CPACK_PACKAGE_NAME}-${PROJECT_VERSION}-${CMAKE_SYSTEM_NAME}-${CMAKE_SYSTEM_PROCESSOR}")

    # The Linux packages (AppImage, tar.gz, deb, rpm, Arch) bundle Qt and are built from one AppDir by
    # scripts/package/package_all_linux.sh, not by CPack

    # Windows (NSIS / ZIP)
    set(CPACK_NSIS_DISPLAY_NAME "Git Flux")
    set(CPACK_NSIS_PACKAGE_NAME "Git Flux")
    set(CPACK_NSIS_MUI_ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/logo.png")
    set(CPACK_NSIS_MUI_UNIICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/logo.png")
    set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
    set(CPACK_NSIS_MODIFY_PATH ON)

    # macOS (DragNDrop / DMG)
    set(CPACK_DMG_VOLUME_NAME "Git Flux")
    set(CPACK_BUNDLE_NAME "Git Flux")

    include(CPack)
endif ()
