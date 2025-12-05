/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 */

#include <ph.h>
#include <phapp.h>
#include <procprv.h>
#include <mapimg.h>
#include <phbasesup.h>

#include "../../mcp_process_api.h"
#include "module_api.h"
#include "../process/process_api.h"

// Context structure for module enumeration callback
typedef struct _MCP_ENUM_MODULE_CONTEXT
{
    PMCP_MODULE_INFO Modules;
    ULONG* Count;
    ULONG* Capacity;
} MCP_ENUM_MODULE_CONTEXT, *PMCP_ENUM_MODULE_CONTEXT;

// Module enumeration callback (file scope for MSVC compatibility)
_Function_class_(PH_ENUM_PROCESS_MODULES_CALLBACK)
static BOOLEAN NTAPI McpEnumModuleCallback(
    _In_ PLDR_DATA_TABLE_ENTRY Module,
    _In_opt_ PVOID Context
    )
{
    PMCP_ENUM_MODULE_CONTEXT enumContext = Context;
    PMCP_MODULE_INFO moduleInfo;
    PPH_STRING fileName = NULL;
    PPH_STRING baseName = NULL;

    // Step 1: Resize array if needed.
    if (*enumContext->Count >= *enumContext->Capacity)
    {
        ULONG newCapacity = *enumContext->Capacity * 2;
        PMCP_MODULE_INFO newModules = PhReAllocate(enumContext->Modules, newCapacity * sizeof(MCP_MODULE_INFO));
        if (!newModules)
            return FALSE;
        enumContext->Modules = newModules;
        *enumContext->Capacity = newCapacity;
    }

    moduleInfo = &enumContext->Modules[*enumContext->Count];
    memset(moduleInfo, 0, sizeof(MCP_MODULE_INFO));

    // Step 2: Copy module information.
    moduleInfo->BaseAddress = Module->DllBase;
    moduleInfo->Size = Module->SizeOfImage;
    // Use ObsoleteLoadCount for compatibility (LoadCount field varies by Windows version)
    moduleInfo->LoadCount = Module->ObsoleteLoadCount;
    moduleInfo->EntryPoint = Module->EntryPoint;

    // Step 3: Convert UNICODE_STRING to PPH_STRING for full DLL name.
    // Note: PhCreateStringEx already returns a referenced object, so no extra PhReferenceObject needed.
    if (Module->FullDllName.Buffer && Module->FullDllName.Length > 0)
    {
        fileName = PhCreateStringEx(Module->FullDllName.Buffer, Module->FullDllName.Length);
        moduleInfo->FileName = fileName;
    }

    // Step 4: Convert UNICODE_STRING to PPH_STRING for base DLL name.
    // Note: PhCreateStringEx already returns a referenced object, so no extra PhReferenceObject needed.
    if (Module->BaseDllName.Buffer && Module->BaseDllName.Length > 0)
    {
        baseName = PhCreateStringEx(Module->BaseDllName.Buffer, Module->BaseDllName.Length);
        moduleInfo->BaseName = baseName;
    }

    (*enumContext->Count)++;
    return TRUE;
}

NTSTATUS McpListModules(
    _In_ HANDLE ProcessId,
    _Out_ PMCP_MODULE_LIST ModuleList
    )
{
    NTSTATUS status;
    HANDLE processHandle = NULL;
    ULONG moduleCount = 0;
    ULONG moduleCapacity = 16;
    PMCP_MODULE_INFO modules = NULL;

    memset(ModuleList, 0, sizeof(MCP_MODULE_LIST));

    // Step 1: Open process with required access rights.
    status = PhOpenProcess(
        &processHandle,
        PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
        ProcessId
        );

    if (!NT_SUCCESS(status))
    {
        // Try with limited information access.
        status = PhOpenProcess(
            &processHandle,
            PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ,
            ProcessId
            );
    }

    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Allocate initial module array.
    modules = PhAllocate(moduleCapacity * sizeof(MCP_MODULE_INFO));
    if (!modules)
    {
        NtClose(processHandle);
        return STATUS_NO_MEMORY;
    }

    // Step 3: Enumerate modules using callback pattern.
    {
        MCP_ENUM_MODULE_CONTEXT context;
        context.Modules = modules;
        context.Count = &moduleCount;
        context.Capacity = &moduleCapacity;

        PH_ENUM_PROCESS_MODULES_PARAMETERS parameters;
        parameters.Callback = McpEnumModuleCallback;
        parameters.Context = &context;
        parameters.Flags = PH_ENUM_PROCESS_MODULES_TRY_MAPPED_FILE_NAME;

        status = PhEnumProcessModulesEx(processHandle, &parameters);

        // Update modules pointer in case callback reallocated the buffer.
        modules = context.Modules;
    }

    NtClose(processHandle);

    if (!NT_SUCCESS(status))
    {
        // Free any modules we allocated.
        {
            ULONG i;
            for (i = 0; i < moduleCount; i++)
            {
                if (modules[i].FileName)
                    PhDereferenceObject(modules[i].FileName);
                if (modules[i].BaseName)
                    PhDereferenceObject(modules[i].BaseName);
            }
        }
        PhFree(modules);
        return status;
    }

    // Step 4: Success - assign to output.
    ModuleList->Modules = modules;
    ModuleList->Count = moduleCount;

    return STATUS_SUCCESS;
}

VOID McpFreeModuleList(
    _Inout_ PMCP_MODULE_LIST ModuleList
    )
{
    ULONG i;

    if (!ModuleList || !ModuleList->Modules)
        return;

    for (i = 0; i < ModuleList->Count; i++)
    {
        if (ModuleList->Modules[i].FileName)
            PhDereferenceObject(ModuleList->Modules[i].FileName);
        if (ModuleList->Modules[i].BaseName)
            PhDereferenceObject(ModuleList->Modules[i].BaseName);
    }

    PhFree(ModuleList->Modules);
    ModuleList->Modules = NULL;
    ModuleList->Count = 0;
}

// Hash cache entry structure
typedef struct _MCP_MODULE_HASH_CACHE_ENTRY
{
    PPH_STRING FilePath;
    LARGE_INTEGER FileSize;
    LARGE_INTEGER LastWriteTime;
    PPH_STRING HashString;
} MCP_MODULE_HASH_CACHE_ENTRY, *PMCP_MODULE_HASH_CACHE_ENTRY;

static MCP_MODULE_HASH_CACHE_ENTRY* McpModuleHashCache = NULL;
static ULONG McpModuleHashCacheCount = 0;
static ULONG McpModuleHashCacheCapacity = 0;
static PH_FAST_LOCK McpModuleHashCacheLock = PH_FAST_LOCK_INIT;

NTSTATUS McpSearchModules(
    _In_ PPH_STRING ModuleName,
    _In_opt_ PPH_STRING ModuleHash,
    _In_opt_ HANDLE ProcessIdFilter,
    _Out_ PMCP_MODULE_SEARCH_RESULT SearchResult
    )
{
    NTSTATUS status;
    PPH_PROCESS_ITEM* processItems = NULL;
    ULONG numberOfProcessItems = 0;
    PMCP_MODULE_SEARCH_MATCH matches = NULL;
    ULONG matchCount = 0;
    ULONG matchCapacity = 0;
    ULONG i;

    memset(SearchResult, 0, sizeof(MCP_MODULE_SEARCH_RESULT));

    // Step 1: Enumerate processes (all or filtered).
    if (ProcessIdFilter)
    {
        PPH_PROCESS_ITEM processItem = PhReferenceProcessItem(ProcessIdFilter);
        if (!processItem)
            return STATUS_NOT_FOUND;

        processItems = PhAllocate(sizeof(PPH_PROCESS_ITEM));
        if (!processItems)
        {
            PhDereferenceObject(processItem);
            return STATUS_NO_MEMORY;
        }
        processItems[0] = processItem;
        numberOfProcessItems = 1;
    }
    else
    {
        PhEnumProcessItems(&processItems, &numberOfProcessItems);
    }

    if (numberOfProcessItems == 0)
    {
        if (ProcessIdFilter)
            PhFree(processItems);
        return STATUS_SUCCESS;
    }

    // Step 1.5: Check if hash matching is requested (not yet implemented).
    if (ModuleHash)
    {
        // Hash matching is not yet implemented - return clear error
        for (i = 0; i < numberOfProcessItems; i++)
        {
            if (processItems[i])
                PhDereferenceObject(processItems[i]);
        }
        if (ProcessIdFilter)
            PhFree(processItems);
        else
            PhFree(processItems);
        return STATUS_NOT_IMPLEMENTED;
    }

    matchCapacity = 16;
    matches = PhAllocate(matchCapacity * sizeof(MCP_MODULE_SEARCH_MATCH));
    if (!matches)
    {
        // Cleanup process items
        for (i = 0; i < numberOfProcessItems; i++)
        {
            if (processItems[i])
                PhDereferenceObject(processItems[i]);
        }
        if (ProcessIdFilter)
            PhFree(processItems);
        else
            PhFree(processItems);
        return STATUS_NO_MEMORY;
    }

    // Step 2: Search each process for matching modules.
    for (i = 0; i < numberOfProcessItems; i++)
    {
        PPH_PROCESS_ITEM processItem = processItems[i];
        MCP_MODULE_LIST moduleList;
        ULONG j;

        if (!processItem)
            continue;

        // Step 3: Get modules for this process.
        status = McpListModules(processItem->ProcessId, &moduleList);
        if (!NT_SUCCESS(status))
            continue;

        // Step 4: Search modules for matches.
        for (j = 0; j < moduleList.Count; j++)
        {
            PMCP_MODULE_INFO moduleInfo = &moduleList.Modules[j];
            BOOLEAN nameMatches = FALSE;

            // Check name match (prefix or exact).
            if (moduleInfo->BaseName)
            {
                if (PhFindStringInStringRef(&moduleInfo->BaseName->sr, &ModuleName->sr, TRUE) != SIZE_MAX)
                    nameMatches = TRUE;
            }
            if (!nameMatches && moduleInfo->FileName)
            {
                if (PhFindStringInStringRef(&moduleInfo->FileName->sr, &ModuleName->sr, TRUE) != SIZE_MAX)
                    nameMatches = TRUE;
            }

            if (!nameMatches)
                continue;

            // Hash matching is checked earlier and returns STATUS_NOT_IMPLEMENTED if requested
            // No need to check here since we've already validated

            // Step 5: Add match.
            if (matchCount >= matchCapacity)
            {
                ULONG newCapacity = matchCapacity * 2;
                PMCP_MODULE_SEARCH_MATCH newMatches = PhReAllocate(matches, newCapacity * sizeof(MCP_MODULE_SEARCH_MATCH));
                if (!newMatches)
                {
                    // Out of memory, break.
                    break;
                }
                matches = newMatches;
                matchCapacity = newCapacity;
            }

            {
                PMCP_MODULE_SEARCH_MATCH match = &matches[matchCount];

                memset(match, 0, sizeof(MCP_MODULE_SEARCH_MATCH));

                match->ProcessId = processItem->ProcessId;
                if (processItem->ProcessName)
                {
                    PhReferenceObject(processItem->ProcessName);
                    match->ProcessName = processItem->ProcessName;
                }

                // Allocate new module info structure.
                match->ModuleInfo = PhAllocate(sizeof(MCP_MODULE_INFO));
                if (match->ModuleInfo)
                {
                    memset(match->ModuleInfo, 0, sizeof(MCP_MODULE_INFO));
                    match->ModuleInfo->BaseAddress = moduleInfo->BaseAddress;
                    match->ModuleInfo->Size = moduleInfo->Size;
                    match->ModuleInfo->LoadCount = moduleInfo->LoadCount;
                    match->ModuleInfo->EntryPoint = moduleInfo->EntryPoint;

                    if (moduleInfo->FileName)
                    {
                        PhReferenceObject(moduleInfo->FileName);
                        match->ModuleInfo->FileName = moduleInfo->FileName;
                    }
                    if (moduleInfo->BaseName)
                    {
                        PhReferenceObject(moduleInfo->BaseName);
                        match->ModuleInfo->BaseName = moduleInfo->BaseName;
                    }
                }

                // Note: VersionInfo and CompanyName would require reading file version info.
                // This can be enhanced later.

                matchCount++;
            }
        }

        McpFreeModuleList(&moduleList);
    }

    // Step 6: Cleanup process items.
    for (i = 0; i < numberOfProcessItems; i++)
    {
        if (processItems[i])
            PhDereferenceObject(processItems[i]);
    }
    PhFree(processItems);

    SearchResult->Matches = matches;
    SearchResult->Count = matchCount;

    return STATUS_SUCCESS;
}

VOID McpFreeModuleSearchResult(
    _Inout_ PMCP_MODULE_SEARCH_RESULT SearchResult
    )
{
    ULONG i;

    if (!SearchResult || !SearchResult->Matches)
        return;

    for (i = 0; i < SearchResult->Count; i++)
    {
        if (SearchResult->Matches[i].ProcessName)
            PhDereferenceObject(SearchResult->Matches[i].ProcessName);
        if (SearchResult->Matches[i].ModuleInfo)
        {
            if (SearchResult->Matches[i].ModuleInfo->FileName)
                PhDereferenceObject(SearchResult->Matches[i].ModuleInfo->FileName);
            if (SearchResult->Matches[i].ModuleInfo->BaseName)
                PhDereferenceObject(SearchResult->Matches[i].ModuleInfo->BaseName);
            PhFree(SearchResult->Matches[i].ModuleInfo);
        }
        if (SearchResult->Matches[i].VersionInfo)
            PhDereferenceObject(SearchResult->Matches[i].VersionInfo);
        if (SearchResult->Matches[i].CompanyName)
            PhDereferenceObject(SearchResult->Matches[i].CompanyName);
    }

    PhFree(SearchResult->Matches);
    SearchResult->Matches = NULL;
    SearchResult->Count = 0;
}

NTSTATUS McpQueryModuleExports(
    _In_ HANDLE ProcessId,
    _In_ PVOID BaseAddress,
    _In_opt_ PPH_STRING ModulePath,
    _Out_ PMCP_MODULE_EXPORT_LIST ExportList
    )
{
    NTSTATUS status;
    HANDLE processHandle = NULL;
    PPH_STRING resolvedModulePath = NULL;
    PH_MAPPED_IMAGE mappedImage;
    PH_REMOTE_MAPPED_IMAGE remoteMappedImage;
    PH_MAPPED_IMAGE_EXPORTS exports;
    BOOLEAN useRemoteImage = FALSE;
    BOOLEAN mappedImageInitialized = FALSE;
    BOOLEAN remoteImageInitialized = FALSE;
    PMCP_MODULE_EXPORT_INFO exportInfos = NULL;
    ULONG exportCapacity = 0;
    ULONG i;

    memset(ExportList, 0, sizeof(MCP_MODULE_EXPORT_LIST));
    memset(&mappedImage, 0, sizeof(mappedImage));
    memset(&remoteMappedImage, 0, sizeof(remoteMappedImage));
    memset(&exports, 0, sizeof(exports));

    // Step 1: Open process with PROCESS_QUERY_INFORMATION | PROCESS_VM_READ
    status = PhOpenProcess(
        &processHandle,
        PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
        ProcessId
        );
    if (!NT_SUCCESS(status))
        return status;

    // Step 2: Resolve module path if not provided
    if (!ModulePath)
    {
        // Option A: Try to find in module list
        {
            MCP_MODULE_LIST moduleList;
            ULONG j;

            memset(&moduleList, 0, sizeof(moduleList));
            status = McpListModules(ProcessId, &moduleList);
            if (NT_SUCCESS(status))
            {
                for (j = 0; j < moduleList.Count; j++)
                {
                    if (moduleList.Modules[j].BaseAddress == BaseAddress)
                    {
                        if (moduleList.Modules[j].FileName)
                        {
                            PhReferenceObject(moduleList.Modules[j].FileName);
                            resolvedModulePath = moduleList.Modules[j].FileName;
                        }
                        break;
                    }
                }
                McpFreeModuleList(&moduleList);
            }
        }

        // Option B: Use PhGetProcessMappedFileName if still not found
        if (!resolvedModulePath)
        {
            status = PhGetProcessMappedFileName(processHandle, BaseAddress, &resolvedModulePath);
            if (!NT_SUCCESS(status))
            {
                resolvedModulePath = NULL;
            }
        }
    }
    else
    {
        PhReferenceObject(ModulePath);
        resolvedModulePath = ModulePath;
    }

    // Step 3: If modulePath is available, use PhLoadMappedImageEx (preferred)
    if (resolvedModulePath)
    {
        PH_STRINGREF modulePathRef = resolvedModulePath->sr;

        status = PhLoadMappedImageEx(&modulePathRef, NULL, &mappedImage);
        if (NT_SUCCESS(status))
        {
            mappedImageInitialized = TRUE;
            useRemoteImage = FALSE;
        }
        else
        {
            // File-based loading failed, fall back to remote parsing
            useRemoteImage = TRUE;
        }
    }
    else
    {
        // No path available, use remote-memory parsing
        useRemoteImage = TRUE;
    }

    // Step 4: If using remote image, initialize and load
    if (useRemoteImage)
    {
        MEMORY_BASIC_INFORMATION memoryInfo;
        SIZE_T returnLength;

        // Get memory region size
        status = NtQueryVirtualMemory(
            processHandle,
            BaseAddress,
            MemoryBasicInformation,
            &memoryInfo,
            sizeof(memoryInfo),
            &returnLength
            );
        if (!NT_SUCCESS(status))
        {
            if (resolvedModulePath)
                PhDereferenceObject(resolvedModulePath);
            NtClose(processHandle);
            return status;
        }

        status = PhInitializeRemoteMappedImage(&remoteMappedImage, NULL, NULL);
        if (!NT_SUCCESS(status))
        {
            if (resolvedModulePath)
                PhDereferenceObject(resolvedModulePath);
            NtClose(processHandle);
            return status;
        }
        remoteImageInitialized = TRUE;

        status = PhLoadRemoteMappedImagePageSize(
            &remoteMappedImage,
            processHandle,
            BaseAddress,
            memoryInfo.RegionSize
            );
        if (!NT_SUCCESS(status))
        {
            PhUnloadRemoteMappedImage(&remoteMappedImage);
            if (resolvedModulePath)
                PhDereferenceObject(resolvedModulePath);
            NtClose(processHandle);
            return status;
        }

        // For remote images, we need to manually parse exports
        // Get export directory entry
        {
            PIMAGE_DATA_DIRECTORY exportDataDirectory = NULL;
            PVOID exportDirectoryBuffer = NULL;
            ULONG exportDirectorySize = 0;
            PIMAGE_EXPORT_DIRECTORY exportDirectory = NULL;
            PULONG addressTable = NULL;
            PULONG namePointerTable = NULL;
            PUSHORT ordinalTable = NULL;
            ULONG addressTableSize = 0;
            ULONG nameTableSize = 0;
            ULONG ordinalTableSize = 0;

            status = PhGetRemoteMappedImageDataEntry(
                &remoteMappedImage,
                IMAGE_DIRECTORY_ENTRY_EXPORT,
                &exportDataDirectory
                );
            if (!NT_SUCCESS(status) || !exportDataDirectory || exportDataDirectory->VirtualAddress == 0)
            {
                PhUnloadRemoteMappedImage(&remoteMappedImage);
                if (resolvedModulePath)
                    PhDereferenceObject(resolvedModulePath);
                NtClose(processHandle);
                return STATUS_INVALID_IMAGE_FORMAT;
            }

            // Read export directory
            status = PhGetRemoteMappedImageDirectoryEntry(
                &remoteMappedImage,
                IMAGE_DIRECTORY_ENTRY_EXPORT,
                &exportDirectoryBuffer,
                &exportDirectorySize
                );
            if (!NT_SUCCESS(status))
            {
                PhUnloadRemoteMappedImage(&remoteMappedImage);
                if (resolvedModulePath)
                    PhDereferenceObject(resolvedModulePath);
                NtClose(processHandle);
                return status;
            }

            exportDirectory = (PIMAGE_EXPORT_DIRECTORY)exportDirectoryBuffer;

            // Allocate arrays for export info
            exportCapacity = exportDirectory->NumberOfFunctions;
            if (exportCapacity == 0)
            {
                PhFree(exportDirectoryBuffer);
                PhUnloadRemoteMappedImage(&remoteMappedImage);
                if (resolvedModulePath)
                    PhDereferenceObject(resolvedModulePath);
                NtClose(processHandle);
                ExportList->Count = 0;
                return STATUS_SUCCESS;
            }

            exportInfos = PhAllocate(exportCapacity * sizeof(MCP_MODULE_EXPORT_INFO));
            if (!exportInfos)
            {
                PhFree(exportDirectoryBuffer);
                PhUnloadRemoteMappedImage(&remoteMappedImage);
                if (resolvedModulePath)
                    PhDereferenceObject(resolvedModulePath);
                NtClose(processHandle);
                return STATUS_NO_MEMORY;
            }
            memset(exportInfos, 0, exportCapacity * sizeof(MCP_MODULE_EXPORT_INFO));

            // Read address table
            addressTableSize = exportDirectory->NumberOfFunctions * sizeof(ULONG);
            addressTable = PhAllocate(addressTableSize);
            if (!addressTable)
            {
                PhFree(exportInfos);
                PhFree(exportDirectoryBuffer);
                PhUnloadRemoteMappedImage(&remoteMappedImage);
                if (resolvedModulePath)
                    PhDereferenceObject(resolvedModulePath);
                NtClose(processHandle);
                return STATUS_NO_MEMORY;
            }

            status = PhReadVirtualMemory(
                processHandle,
                PTR_ADD_OFFSET(BaseAddress, exportDirectory->AddressOfFunctions),
                addressTable,
                addressTableSize,
                NULL
                );
            if (!NT_SUCCESS(status))
            {
                PhFree(addressTable);
                PhFree(exportInfos);
                PhFree(exportDirectoryBuffer);
                PhUnloadRemoteMappedImage(&remoteMappedImage);
                if (resolvedModulePath)
                    PhDereferenceObject(resolvedModulePath);
                NtClose(processHandle);
                return status;
            }

            // Read name pointer table and ordinal table if available
            if (exportDirectory->NumberOfNames > 0 && exportDirectory->AddressOfNames != 0)
            {
                nameTableSize = exportDirectory->NumberOfNames * sizeof(ULONG);
                namePointerTable = PhAllocate(nameTableSize);
                if (namePointerTable)
                {
                    status = PhReadVirtualMemory(
                        processHandle,
                        PTR_ADD_OFFSET(BaseAddress, exportDirectory->AddressOfNames),
                        namePointerTable,
                        nameTableSize,
                        NULL
                        );
                    if (!NT_SUCCESS(status))
                    {
                        PhFree(namePointerTable);
                        namePointerTable = NULL;
                    }
                }

                if (exportDirectory->AddressOfNameOrdinals != 0)
                {
                    ordinalTableSize = exportDirectory->NumberOfNames * sizeof(USHORT);
                    ordinalTable = PhAllocate(ordinalTableSize);
                    if (ordinalTable)
                    {
                        status = PhReadVirtualMemory(
                            processHandle,
                            PTR_ADD_OFFSET(BaseAddress, exportDirectory->AddressOfNameOrdinals),
                            ordinalTable,
                            ordinalTableSize,
                            NULL
                            );
                        if (!NT_SUCCESS(status))
                        {
                            PhFree(ordinalTable);
                            ordinalTable = NULL;
                        }
                    }
                }
            }

            // Populate export info array
            {
                ULONG exportIndex = 0;
                ULONG nameIndex;

                for (i = 0; i < exportDirectory->NumberOfFunctions; i++)
                {
                    ULONG rva = addressTable[i];
                    if (rva == 0)
                        continue; // Skip null entries

                    exportInfos[exportIndex].Ordinal = (USHORT)(exportDirectory->Base + i);
                    exportInfos[exportIndex].Address = PTR_ADD_OFFSET(BaseAddress, rva);

                    // Check if this is a forwarded export
                    if (rva >= exportDataDirectory->VirtualAddress &&
                        rva < exportDataDirectory->VirtualAddress + exportDataDirectory->Size)
                    {
                        // This is a forwarded export - read the forwarded name
                        CHAR forwardedNameBuffer[256];
                        SIZE_T bytesRead = 0;

                        status = PhReadVirtualMemory(
                            processHandle,
                            PTR_ADD_OFFSET(BaseAddress, rva),
                            forwardedNameBuffer,
                            sizeof(forwardedNameBuffer) - 1,
                            &bytesRead
                            );
                        if (NT_SUCCESS(status) && bytesRead > 0)
                        {
                            forwardedNameBuffer[bytesRead] = 0;
                            exportInfos[exportIndex].ForwardedName = PhConvertUtf8ToUtf16Ex(forwardedNameBuffer, bytesRead);
                        }
                    }

                    // Find name if available
                    if (namePointerTable && ordinalTable)
                    {
                        for (nameIndex = 0; nameIndex < exportDirectory->NumberOfNames; nameIndex++)
                        {
                            if (ordinalTable[nameIndex] == i)
                            {
                                ULONG nameRva = namePointerTable[nameIndex];
                                CHAR nameBuffer[256];
                                SIZE_T nameBytesRead = 0;

                                status = PhReadVirtualMemory(
                                    processHandle,
                                    PTR_ADD_OFFSET(BaseAddress, nameRva),
                                    nameBuffer,
                                    sizeof(nameBuffer) - 1,
                                    &nameBytesRead
                                    );
                                if (NT_SUCCESS(status) && nameBytesRead > 0)
                                {
                                    nameBuffer[nameBytesRead] = 0;
                                    exportInfos[exportIndex].Name = PhConvertUtf8ToUtf16Ex(nameBuffer, nameBytesRead);
                                }
                                break;
                            }
                        }
                    }

                    exportIndex++;
                }

                ExportList->Exports = exportInfos;
                ExportList->Count = exportIndex;
            }

            // Cleanup
            if (ordinalTable)
                PhFree(ordinalTable);
            if (namePointerTable)
                PhFree(namePointerTable);
            PhFree(addressTable);
            PhFree(exportDirectoryBuffer);
            PhUnloadRemoteMappedImage(&remoteMappedImage);
            if (resolvedModulePath)
                PhDereferenceObject(resolvedModulePath);
            NtClose(processHandle);
            return STATUS_SUCCESS;
        }
    }

    // Step 5: Get exports using file-based mapped image
    status = PhGetMappedImageExports(&exports, &mappedImage);
    if (!NT_SUCCESS(status))
    {
        PhUnloadMappedImage(&mappedImage);
        if (resolvedModulePath)
            PhDereferenceObject(resolvedModulePath);
        NtClose(processHandle);
        return status;
    }

    // Step 6: Allocate export info array
    exportCapacity = exports.NumberOfEntries;
    if (exportCapacity == 0)
    {
        PhUnloadMappedImage(&mappedImage);
        if (resolvedModulePath)
            PhDereferenceObject(resolvedModulePath);
        NtClose(processHandle);
        ExportList->Count = 0;
        return STATUS_SUCCESS;
    }

    exportInfos = PhAllocate(exportCapacity * sizeof(MCP_MODULE_EXPORT_INFO));
    if (!exportInfos)
    {
        PhUnloadMappedImage(&mappedImage);
        if (resolvedModulePath)
            PhDereferenceObject(resolvedModulePath);
        NtClose(processHandle);
        return STATUS_NO_MEMORY;
    }
    memset(exportInfos, 0, exportCapacity * sizeof(MCP_MODULE_EXPORT_INFO));

    // Step 7: Iterate exports and populate array
    {
        ULONG exportIndex = 0;

        for (i = 0; i < exports.NumberOfEntries; i++)
        {
            PH_MAPPED_IMAGE_EXPORT_ENTRY entry;
            PH_MAPPED_IMAGE_EXPORT_FUNCTION function;

            status = PhGetMappedImageExportEntry(&exports, i, &entry);
            if (!NT_SUCCESS(status))
                continue;

            exportInfos[exportIndex].Ordinal = entry.Ordinal;
            if (entry.Name)
            {
                exportInfos[exportIndex].Name = PhConvertUtf8ToUtf16(entry.Name);
            }

            // Get function address and check for forwarding
            status = PhGetMappedImageExportFunction(&exports, entry.Name, entry.Ordinal, &function);
            if (NT_SUCCESS(status))
            {
                exportInfos[exportIndex].Address = function.Function;
                if (function.ForwardedName)
                {
                    exportInfos[exportIndex].ForwardedName = PhConvertUtf8ToUtf16(function.ForwardedName);
                }
            }
            else
            {
                // Fallback: calculate address from RVA
                if (exports.AddressTable && i < exports.ExportDirectory->NumberOfFunctions)
                {
                    ULONG rva = exports.AddressTable[i];
                    if (rva != 0)
                    {
                        exportInfos[exportIndex].Address = PTR_ADD_OFFSET(BaseAddress, rva);
                    }
                }
            }

            exportIndex++;
        }

        ExportList->Exports = exportInfos;
        ExportList->Count = exportIndex;
    }

    // Cleanup
    PhUnloadMappedImage(&mappedImage);
    if (resolvedModulePath)
        PhDereferenceObject(resolvedModulePath);
    NtClose(processHandle);

    return STATUS_SUCCESS;
}

VOID McpFreeModuleExportList(
    _Inout_ PMCP_MODULE_EXPORT_LIST ExportList
    )
{
    ULONG i;

    if (!ExportList || !ExportList->Exports)
        return;

    for (i = 0; i < ExportList->Count; i++)
    {
        if (ExportList->Exports[i].Name)
            PhDereferenceObject(ExportList->Exports[i].Name);
        if (ExportList->Exports[i].ForwardedName)
            PhDereferenceObject(ExportList->Exports[i].ForwardedName);
    }

    PhFree(ExportList->Exports);
    ExportList->Exports = NULL;
    ExportList->Count = 0;
}

NTSTATUS McpQueryModuleImports(
    _In_ HANDLE ProcessId,
    _In_ PVOID BaseAddress,
    _In_opt_ PPH_STRING ModulePath,
    _In_ BOOLEAN IncludeDelayImports,
    _Out_ PMCP_MODULE_IMPORT_LIST ImportList
    )
{
    NTSTATUS status;
    HANDLE processHandle = NULL;
    PPH_STRING resolvedModulePath = NULL;
    PH_MAPPED_IMAGE mappedImage;
    PH_MAPPED_IMAGE_IMPORTS imports;
    BOOLEAN useRemoteImage = FALSE;
    PMCP_MODULE_IMPORT_DLL_INFO importDllInfos = NULL;
    ULONG importDllCapacity = 0;
    ULONG i;

    memset(ImportList, 0, sizeof(MCP_MODULE_IMPORT_LIST));
    memset(&mappedImage, 0, sizeof(mappedImage));
    memset(&imports, 0, sizeof(imports));

    // Step 1: Open process and resolve module path (same logic as exports)
    status = PhOpenProcess(
        &processHandle,
        PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
        ProcessId
        );
    if (!NT_SUCCESS(status))
        return status;

    if (!ModulePath)
    {
        // Option A: Try to find in module list
        {
            MCP_MODULE_LIST moduleList;
            ULONG j;

            memset(&moduleList, 0, sizeof(moduleList));
            status = McpListModules(ProcessId, &moduleList);
            if (NT_SUCCESS(status))
            {
                for (j = 0; j < moduleList.Count; j++)
                {
                    if (moduleList.Modules[j].BaseAddress == BaseAddress)
                    {
                        if (moduleList.Modules[j].FileName)
                        {
                            PhReferenceObject(moduleList.Modules[j].FileName);
                            resolvedModulePath = moduleList.Modules[j].FileName;
                        }
                        break;
                    }
                }
                McpFreeModuleList(&moduleList);
            }
        }

        // Option B: Use PhGetProcessMappedFileName if still not found
        if (!resolvedModulePath)
        {
            status = PhGetProcessMappedFileName(processHandle, BaseAddress, &resolvedModulePath);
            if (!NT_SUCCESS(status))
            {
                resolvedModulePath = NULL;
            }
        }
    }
    else
    {
        PhReferenceObject(ModulePath);
        resolvedModulePath = ModulePath;
    }

    // Step 2: Map module image using file-based approach (remote parsing not yet implemented for imports)
    if (!resolvedModulePath)
    {
        NtClose(processHandle);
        return STATUS_NOT_SUPPORTED; // Remote import parsing not yet implemented
    }

    {
        PH_STRINGREF modulePathRef = resolvedModulePath->sr;

        status = PhLoadMappedImageEx(&modulePathRef, NULL, &mappedImage);
        if (!NT_SUCCESS(status))
        {
            if (resolvedModulePath)
                PhDereferenceObject(resolvedModulePath);
            NtClose(processHandle);
            return status;
        }
    }

    // Step 3: Get imports using file-based mapped image
    imports.Flags = IncludeDelayImports ? PH_MAPPED_IMAGE_DELAY_IMPORTS : 0;
    status = PhGetMappedImageImports(&imports, &mappedImage);
    if (!NT_SUCCESS(status))
    {
        PhUnloadMappedImage(&mappedImage);
        if (resolvedModulePath)
            PhDereferenceObject(resolvedModulePath);
        NtClose(processHandle);
        return status;
    }

    // Step 4: Allocate import DLL info array
    importDllCapacity = imports.NumberOfDlls;
    if (importDllCapacity == 0)
    {
        PhUnloadMappedImage(&mappedImage);
        if (resolvedModulePath)
            PhDereferenceObject(resolvedModulePath);
        NtClose(processHandle);
        ImportList->Count = 0;
        return STATUS_SUCCESS;
    }

    importDllInfos = PhAllocate(importDllCapacity * sizeof(MCP_MODULE_IMPORT_DLL_INFO));
    if (!importDllInfos)
    {
        PhUnloadMappedImage(&mappedImage);
        if (resolvedModulePath)
            PhDereferenceObject(resolvedModulePath);
        NtClose(processHandle);
        return STATUS_NO_MEMORY;
    }
    memset(importDllInfos, 0, importDllCapacity * sizeof(MCP_MODULE_IMPORT_DLL_INFO));

    // Step 5: Iterate import DLLs
    for (i = 0; i < imports.NumberOfDlls; i++)
    {
        PH_MAPPED_IMAGE_IMPORT_DLL importDll;
        PMCP_MODULE_IMPORT_DLL_INFO dllInfo = &importDllInfos[i];
        PMCP_MODULE_IMPORT_ENTRY_INFO entries = NULL;
        ULONG j;

        status = PhGetMappedImageImportDll(&imports, i, &importDll);
        if (!NT_SUCCESS(status))
            continue;

        if (importDll.Name)
        {
            dllInfo->DllName = PhConvertUtf8ToUtf16(importDll.Name);
        }

        // Step 6: Iterate entries for this DLL
        dllInfo->EntryCount = importDll.NumberOfEntries;
        if (dllInfo->EntryCount > 0)
        {
            entries = PhAllocate(dllInfo->EntryCount * sizeof(MCP_MODULE_IMPORT_ENTRY_INFO));
            if (entries)
            {
                memset(entries, 0, dllInfo->EntryCount * sizeof(MCP_MODULE_IMPORT_ENTRY_INFO));

                for (j = 0; j < importDll.NumberOfEntries; j++)
                {
                    PH_MAPPED_IMAGE_IMPORT_ENTRY entry;

                    status = PhGetMappedImageImportEntry(&importDll, j, &entry);
                    if (NT_SUCCESS(status))
                    {
                        if (entry.Name)
                        {
                            entries[j].Name = PhConvertUtf8ToUtf16(entry.Name);
                            entries[j].Hint = entry.NameHint;
                        }
                        else
                        {
                            entries[j].Ordinal = entry.Ordinal;
                        }
                    }
                }

                dllInfo->Entries = entries;
            }
        }
    }

    ImportList->ImportDlls = importDllInfos;
    ImportList->Count = imports.NumberOfDlls;

    // Cleanup
    PhUnloadMappedImage(&mappedImage);
    if (resolvedModulePath)
        PhDereferenceObject(resolvedModulePath);
    NtClose(processHandle);

    return STATUS_SUCCESS;
}

VOID McpFreeModuleImportList(
    _Inout_ PMCP_MODULE_IMPORT_LIST ImportList
    )
{
    ULONG i, j;

    if (!ImportList || !ImportList->ImportDlls)
        return;

    for (i = 0; i < ImportList->Count; i++)
    {
        if (ImportList->ImportDlls[i].DllName)
            PhDereferenceObject(ImportList->ImportDlls[i].DllName);
        if (ImportList->ImportDlls[i].Entries)
        {
            for (j = 0; j < ImportList->ImportDlls[i].EntryCount; j++)
            {
                if (ImportList->ImportDlls[i].Entries[j].Name)
                    PhDereferenceObject(ImportList->ImportDlls[i].Entries[j].Name);
            }
            PhFree(ImportList->ImportDlls[i].Entries);
        }
    }

    PhFree(ImportList->ImportDlls);
    ImportList->ImportDlls = NULL;
    ImportList->Count = 0;
}

NTSTATUS McpListProcessModulesBySignature(
    _In_opt_ PPH_STRING ModuleHash,
    _In_opt_ PPH_STRING CompanyName,
    _In_opt_ PPH_STRING ModuleName,
    _In_opt_ HANDLE ProcessIdFilter,
    _Out_ PMCP_MODULE_SEARCH_RESULT SearchResult
    )
{
    NTSTATUS status;
    PPH_PROCESS_ITEM* processItems = NULL;
    ULONG numberOfProcessItems = 0;
    PMCP_MODULE_SEARCH_MATCH matches = NULL;
    ULONG matchCount = 0;
    ULONG matchCapacity = 0;
    ULONG i, j;

    memset(SearchResult, 0, sizeof(MCP_MODULE_SEARCH_RESULT));

    // At least one filter must be provided.
    if (!ModuleHash && !CompanyName && !ModuleName)
    {
        return STATUS_INVALID_PARAMETER;
    }

    // Step 1: If only moduleName and/or companyName provided (no hash), reuse existing search.
    if (!ModuleHash)
    {
        if (!ModuleName)
        {
            // Company name only - enumerate all modules and filter by company name.
            // Enumerate processes (all or filtered).
            if (ProcessIdFilter)
            {
                PPH_PROCESS_ITEM processItem = PhReferenceProcessItem(ProcessIdFilter);
                if (!processItem)
                    return STATUS_NOT_FOUND;

                processItems = PhAllocate(sizeof(PPH_PROCESS_ITEM));
                if (!processItems)
                {
                    PhDereferenceObject(processItem);
                    return STATUS_NO_MEMORY;
                }
                processItems[0] = processItem;
                numberOfProcessItems = 1;
            }
            else
            {
                PhEnumProcessItems(&processItems, &numberOfProcessItems);
            }

            if (numberOfProcessItems == 0)
            {
                // No processes to search - clean up and return empty result.
                if (processItems)
                    PhFree(processItems);
                SearchResult->Matches = NULL;
                SearchResult->Count = 0;
                return STATUS_SUCCESS;
            }

            matchCapacity = 16;
            matches = PhAllocate(matchCapacity * sizeof(MCP_MODULE_SEARCH_MATCH));
            if (!matches)
            {
                for (i = 0; i < numberOfProcessItems; i++)
                {
                    if (processItems[i])
                        PhDereferenceObject(processItems[i]);
                }
                PhFree(processItems);
                return STATUS_NO_MEMORY;
            }

            // Enumerate all modules and filter by company name.
            for (i = 0; i < numberOfProcessItems; i++)
            {
                PPH_PROCESS_ITEM processItem = processItems[i];
                MCP_MODULE_LIST moduleList;
                ULONG j;

                if (!processItem)
                    continue;

                // Get modules for this process.
                status = McpListModules(processItem->ProcessId, &moduleList);
                if (!NT_SUCCESS(status))
                    continue;

                // Filter modules by company name.
                for (j = 0; j < moduleList.Count; j++)
                {
                    PMCP_MODULE_INFO moduleInfo = &moduleList.Modules[j];
                    BOOLEAN companyMatches = FALSE;

                    if (moduleInfo->FileName)
                    {
                        PH_IMAGE_VERSION_INFO versionInfo;
                        PhInitializeImageVersionInfoEx(&versionInfo, &moduleInfo->FileName->sr, TRUE);

                        if (!PhIsNullOrEmptyString(versionInfo.CompanyName))
                        {
                            if (PhFindStringInStringRef(&versionInfo.CompanyName->sr, &CompanyName->sr, TRUE) != SIZE_MAX)
                            {
                                companyMatches = TRUE;
                            }
                        }

                        PhDeleteImageVersionInfo(&versionInfo);
                    }

                    if (companyMatches)
                    {
                        if (matchCount >= matchCapacity)
                        {
                            ULONG newCapacity = matchCapacity * 2;
                            PMCP_MODULE_SEARCH_MATCH newMatches = PhReAllocate(matches, newCapacity * sizeof(MCP_MODULE_SEARCH_MATCH));
                            if (!newMatches)
                            {
                                // Out of memory - free collected matches and return error.
                                McpFreeModuleList(&moduleList);
                                // Free all collected matches and their referenced strings.
                                for (ULONG k = 0; k < matchCount; k++)
                                {
                                    if (matches[k].ProcessName)
                                        PhDereferenceObject(matches[k].ProcessName);
                                    if (matches[k].ModuleInfo)
                                    {
                                        if (matches[k].ModuleInfo->FileName)
                                            PhDereferenceObject(matches[k].ModuleInfo->FileName);
                                        if (matches[k].ModuleInfo->BaseName)
                                            PhDereferenceObject(matches[k].ModuleInfo->BaseName);
                                        PhFree(matches[k].ModuleInfo);
                                    }
                                }
                                PhFree(matches);
                                // Cleanup process items.
                                for (i = 0; i < numberOfProcessItems; i++)
                                {
                                    if (processItems[i])
                                        PhDereferenceObject(processItems[i]);
                                }
                                PhFree(processItems);
                                // Return error - no partial results on OOM.
                                return STATUS_NO_MEMORY;
                            }
                            matches = newMatches;
                            matchCapacity = newCapacity;
                        }

                        // Create match entry with deep-copied module info.
                        PMCP_MODULE_SEARCH_MATCH match = &matches[matchCount];
                        memset(match, 0, sizeof(MCP_MODULE_SEARCH_MATCH));

                        match->ProcessId = processItem->ProcessId;
                        if (processItem->ProcessName)
                        {
                            PhReferenceObject(processItem->ProcessName);
                            match->ProcessName = processItem->ProcessName;
                        }

                        // Allocate new module info structure and deep-copy.
                        match->ModuleInfo = PhAllocate(sizeof(MCP_MODULE_INFO));
                        if (match->ModuleInfo)
                        {
                            memset(match->ModuleInfo, 0, sizeof(MCP_MODULE_INFO));
                            match->ModuleInfo->BaseAddress = moduleInfo->BaseAddress;
                            match->ModuleInfo->Size = moduleInfo->Size;
                            match->ModuleInfo->LoadCount = moduleInfo->LoadCount;
                            match->ModuleInfo->EntryPoint = moduleInfo->EntryPoint;

                            if (moduleInfo->FileName)
                            {
                                PhReferenceObject(moduleInfo->FileName);
                                match->ModuleInfo->FileName = moduleInfo->FileName;
                            }
                            if (moduleInfo->BaseName)
                            {
                                PhReferenceObject(moduleInfo->BaseName);
                                match->ModuleInfo->BaseName = moduleInfo->BaseName;
                            }
                        }

                        matchCount++;
                    }
                }

                McpFreeModuleList(&moduleList);
            }

cleanup_company_only:
            // Cleanup process items.
            for (i = 0; i < numberOfProcessItems; i++)
            {
                if (processItems[i])
                    PhDereferenceObject(processItems[i]);
            }
            PhFree(processItems);

            SearchResult->Matches = matches;
            SearchResult->Count = matchCount;

            return STATUS_SUCCESS;
        }

        // Call existing McpSearchModules with module name.
        status = McpSearchModules(ModuleName, NULL, ProcessIdFilter, SearchResult);
        if (!NT_SUCCESS(status))
        {
            return status;
        }

        // Filter by company name if provided.
        if (CompanyName && SearchResult->Count > 0)
        {
            PMCP_MODULE_SEARCH_MATCH filteredMatches = NULL;
            PMCP_MODULE_SEARCH_MATCH originalMatches = SearchResult->Matches;
            ULONG originalCount = SearchResult->Count;
            ULONG filteredCount = 0;
            ULONG filteredCapacity = 0;

            for (i = 0; i < originalCount; i++)
            {
                PMCP_MODULE_SEARCH_MATCH match = &originalMatches[i];
                BOOLEAN companyMatches = FALSE;

                // Get version info for this module to check company name.
                if (match->ModuleInfo && match->ModuleInfo->FileName)
                {
                    PH_IMAGE_VERSION_INFO versionInfo;
                    PhInitializeImageVersionInfoEx(&versionInfo, &match->ModuleInfo->FileName->sr, TRUE);

                    if (!PhIsNullOrEmptyString(versionInfo.CompanyName))
                    {
                        if (PhFindStringInStringRef(&versionInfo.CompanyName->sr, &CompanyName->sr, TRUE) != SIZE_MAX)
                        {
                            companyMatches = TRUE;
                        }
                    }

                    PhDeleteImageVersionInfo(&versionInfo);
                }

                if (companyMatches)
                {
                    if (filteredCount >= filteredCapacity)
                    {
                        ULONG newCapacity = filteredCapacity == 0 ? 16 : filteredCapacity * 2;
                        PMCP_MODULE_SEARCH_MATCH newMatches = PhReAllocate(filteredMatches, newCapacity * sizeof(MCP_MODULE_SEARCH_MATCH));
                        if (!newMatches)
                        {
                            // Free what we've allocated so far (shallow copies, so just free the array).
                            if (filteredMatches)
                                PhFree(filteredMatches);
                            // Free original matches (including all references).
                            McpFreeModuleSearchResult(SearchResult);
                            return STATUS_NO_MEMORY;
                        }
                        filteredMatches = newMatches;
                        filteredCapacity = newCapacity;
                    }

                    // Copy match (shallow copy - references are kept).
                    filteredMatches[filteredCount] = *match;
                    filteredCount++;
                }
                else
                {
                    // This entry doesn't match - free its references before we lose the pointer.
                    if (match->ProcessName)
                        PhDereferenceObject(match->ProcessName);
                    if (match->ModuleInfo)
                    {
                        if (match->ModuleInfo->FileName)
                            PhDereferenceObject(match->ModuleInfo->FileName);
                        if (match->ModuleInfo->BaseName)
                            PhDereferenceObject(match->ModuleInfo->BaseName);
                        PhFree(match->ModuleInfo);
                    }
                }
            }

            // Free original matches array (referenced objects have been either moved to filteredMatches or freed above).
            PhFree(originalMatches);

            // Update result with filtered matches.
            SearchResult->Matches = filteredMatches;
            SearchResult->Count = filteredCount;
        }

        return STATUS_SUCCESS;
    }

    // Step 2: Hash provided - need to enumerate and hash modules.
    // Enumerate processes (all or filtered).
    if (ProcessIdFilter)
    {
        PPH_PROCESS_ITEM processItem = PhReferenceProcessItem(ProcessIdFilter);
        if (!processItem)
            return STATUS_NOT_FOUND;

        processItems = PhAllocate(sizeof(PPH_PROCESS_ITEM));
        if (!processItems)
        {
            PhDereferenceObject(processItem);
            return STATUS_NO_MEMORY;
        }
        processItems[0] = processItem;
        numberOfProcessItems = 1;
    }
    else
    {
        PhEnumProcessItems(&processItems, &numberOfProcessItems);
    }

    if (numberOfProcessItems == 0)
    {
        if (ProcessIdFilter)
            PhFree(processItems);
        return STATUS_SUCCESS;
    }

    matchCapacity = 16;
    matches = PhAllocate(matchCapacity * sizeof(MCP_MODULE_SEARCH_MATCH));
    if (!matches)
    {
        for (i = 0; i < numberOfProcessItems; i++)
        {
            if (processItems[i])
                PhDereferenceObject(processItems[i]);
        }
        if (ProcessIdFilter)
            PhFree(processItems);
        else
            PhFree(processItems);
        return STATUS_NO_MEMORY;
    }

    // Step 3: Search each process for matching modules.
    for (i = 0; i < numberOfProcessItems; i++)
    {
        PPH_PROCESS_ITEM processItem = processItems[i];
        MCP_MODULE_LIST moduleList;
        ULONG j;

        if (!processItem)
            continue;

        // Get modules for this process.
        status = McpListModules(processItem->ProcessId, &moduleList);
        if (!NT_SUCCESS(status))
            continue;

        // Search modules for matches.
        for (j = 0; j < moduleList.Count; j++)
        {
            PMCP_MODULE_INFO moduleInfo = &moduleList.Modules[j];
            BOOLEAN nameMatches = TRUE;
            BOOLEAN companyMatches = TRUE;
            BOOLEAN hashMatches = FALSE;

            // Check name match if provided.
            if (ModuleName)
            {
                nameMatches = FALSE;
                if (moduleInfo->BaseName)
                {
                    if (PhFindStringInStringRef(&moduleInfo->BaseName->sr, &ModuleName->sr, TRUE) != SIZE_MAX)
                        nameMatches = TRUE;
                }
                if (!nameMatches && moduleInfo->FileName)
                {
                    if (PhFindStringInStringRef(&moduleInfo->FileName->sr, &ModuleName->sr, TRUE) != SIZE_MAX)
                        nameMatches = TRUE;
                }
            }

            // Check company name match if provided.
            if (CompanyName && nameMatches && moduleInfo->FileName)
            {
                PH_IMAGE_VERSION_INFO versionInfo;
                PhInitializeImageVersionInfoEx(&versionInfo, &moduleInfo->FileName->sr, TRUE);

                companyMatches = FALSE;
                if (!PhIsNullOrEmptyString(versionInfo.CompanyName))
                {
                    if (PhFindStringInStringRef(&versionInfo.CompanyName->sr, &CompanyName->sr, TRUE) != SIZE_MAX)
                    {
                        companyMatches = TRUE;
                    }
                }

                PhDeleteImageVersionInfo(&versionInfo);
            }

            // Only hash if name and company match (if provided).
            if (nameMatches && companyMatches && moduleInfo->FileName)
            {
                PPH_STRING calculatedHash = NULL;
                BOOLEAN foundInCache = FALSE;

                // Step 4: Check hash cache.
                PhAcquireFastLockShared(&McpModuleHashCacheLock);
                for (ULONG k = 0; k < McpModuleHashCacheCount; k++)
                {
                    PMCP_MODULE_HASH_CACHE_ENTRY cacheEntry = &McpModuleHashCache[k];
                    if (PhEqualStringRef(&cacheEntry->FilePath->sr, &moduleInfo->FileName->sr, TRUE))
                    {
                        // Check file size and last write time to verify cache is still valid.
                        HANDLE fileHandle = NULL;
                        FILE_STANDARD_INFORMATION fileInfo;
                        LARGE_INTEGER lastWriteTime;

                        if (NT_SUCCESS(PhCreateFile(
                            &fileHandle,
                            &moduleInfo->FileName->sr,
                            FILE_GENERIC_READ,
                            FILE_ATTRIBUTE_NORMAL,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            FILE_OPEN,
                            FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT
                            )))
                        {
                            FILE_BASIC_INFORMATION basicInfo;
                            if (NT_SUCCESS(PhGetFileStandardInformation(fileHandle, &fileInfo)) &&
                                NT_SUCCESS(PhGetFileBasicInformation(fileHandle, &basicInfo)))
                            {
                                lastWriteTime = basicInfo.LastWriteTime;
                                if (fileInfo.EndOfFile.QuadPart == cacheEntry->FileSize.QuadPart &&
                                    lastWriteTime.QuadPart == cacheEntry->LastWriteTime.QuadPart)
                                {
                                    // Cache hit.
                                    PhReferenceObject(cacheEntry->HashString);
                                    calculatedHash = cacheEntry->HashString;
                                    foundInCache = TRUE;
                                }
                            }
                            NtClose(fileHandle);
                        }
                        break;
                    }
                }
                PhReleaseFastLockShared(&McpModuleHashCacheLock);

                // Step 5: Calculate hash if not in cache.
                if (!foundInCache)
                {
                    HANDLE fileHandle = NULL;
                    PH_HASH_CONTEXT hashContext;
                    LARGE_INTEGER fileSize;
                    ULONG64 bytesRemaining;
                    BYTE buffer[PAGE_SIZE * 2];
                    ULONG bytesRead;

                    status = PhCreateFile(
                        &fileHandle,
                        &moduleInfo->FileName->sr,
                        FILE_GENERIC_READ,
                        FILE_ATTRIBUTE_NORMAL,
                        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                        FILE_OPEN,
                        FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT
                        );

                    if (NT_SUCCESS(status))
                    {
                        if (NT_SUCCESS(PhGetFileSize(fileHandle, &fileSize)) &&
                            NT_SUCCESS(PhInitializeHash(&hashContext, Sha256HashAlgorithm)))
                        {
                            bytesRemaining = fileSize.QuadPart;

                            while (bytesRemaining > 0)
                            {
                                ULONG toRead = (ULONG)min(bytesRemaining, sizeof(buffer));
                                status = PhReadFile(fileHandle, buffer, toRead, NULL, &bytesRead);
                                if (!NT_SUCCESS(status) || bytesRead == 0)
                                    break;

                                PhUpdateHash(&hashContext, buffer, bytesRead);
                                bytesRemaining -= bytesRead;
                            }

                            if (NT_SUCCESS(status))
                            {
                                status = PhFinalHashString(&hashContext, &calculatedHash);
                            }
                        }

                        NtClose(fileHandle);
                    }

                    // Step 6: Add to cache (if successful).
                    if (NT_SUCCESS(status) && calculatedHash)
                    {
                        FILE_STANDARD_INFORMATION fileInfo;
                        LARGE_INTEGER lastWriteTime;

                        if (NT_SUCCESS(PhCreateFile(
                            &fileHandle,
                            &moduleInfo->FileName->sr,
                            FILE_GENERIC_READ,
                            FILE_ATTRIBUTE_NORMAL,
                            FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
                            FILE_OPEN,
                            FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT
                            )))
                        {
                            FILE_BASIC_INFORMATION basicInfo;
                            if (NT_SUCCESS(PhGetFileStandardInformation(fileHandle, &fileInfo)) &&
                                NT_SUCCESS(PhGetFileBasicInformation(fileHandle, &basicInfo)))
                            {
                                lastWriteTime = basicInfo.LastWriteTime;
                                PhAcquireFastLockExclusive(&McpModuleHashCacheLock);

                                // Check if cache is full (limit 1000 entries).
                                if (McpModuleHashCacheCount >= 1000)
                                {
                                    // Simple LRU: remove first entry (oldest).
                                    if (McpModuleHashCache[0].FilePath)
                                        PhDereferenceObject(McpModuleHashCache[0].FilePath);
                                    if (McpModuleHashCache[0].HashString)
                                        PhDereferenceObject(McpModuleHashCache[0].HashString);
                                    memmove(&McpModuleHashCache[0], &McpModuleHashCache[1], (McpModuleHashCacheCount - 1) * sizeof(MCP_MODULE_HASH_CACHE_ENTRY));
                                    McpModuleHashCacheCount--;
                                }

                                // Add new entry.
                                if (McpModuleHashCacheCount >= McpModuleHashCacheCapacity)
                                {
                                    ULONG newCapacity = McpModuleHashCacheCapacity == 0 ? 16 : McpModuleHashCacheCapacity * 2;
                                    PMCP_MODULE_HASH_CACHE_ENTRY newCache = PhReAllocate(McpModuleHashCache, newCapacity * sizeof(MCP_MODULE_HASH_CACHE_ENTRY));
                                    if (newCache)
                                    {
                                        McpModuleHashCache = newCache;
                                        McpModuleHashCacheCapacity = newCapacity;
                                    }
                                }

                                if (McpModuleHashCacheCount < McpModuleHashCacheCapacity)
                                {
                                    PMCP_MODULE_HASH_CACHE_ENTRY cacheEntry = &McpModuleHashCache[McpModuleHashCacheCount];
                                    PhReferenceObject(moduleInfo->FileName);
                                    cacheEntry->FilePath = moduleInfo->FileName;
                                    cacheEntry->FileSize = fileInfo.EndOfFile;
                                    cacheEntry->LastWriteTime = lastWriteTime;
                                    PhReferenceObject(calculatedHash);
                                    cacheEntry->HashString = calculatedHash;
                                    McpModuleHashCacheCount++;
                                }

                                PhReleaseFastLockExclusive(&McpModuleHashCacheLock);
                            }

                            NtClose(fileHandle);
                        }
                    }
                }

                // Step 7: Compare hash.
                if (calculatedHash)
                {
                    if (PhEqualStringRef(&calculatedHash->sr, &ModuleHash->sr, FALSE))
                    {
                        hashMatches = TRUE;
                    }
                    PhDereferenceObject(calculatedHash);
                }
            }

            if (nameMatches && companyMatches && hashMatches)
            {
                // Step 8: Add match.
                if (matchCount >= matchCapacity)
                {
                    ULONG newCapacity = matchCapacity * 2;
                    PMCP_MODULE_SEARCH_MATCH newMatches = PhReAllocate(matches, newCapacity * sizeof(MCP_MODULE_SEARCH_MATCH));
                    if (!newMatches)
                    {
                        break;
                    }
                    matches = newMatches;
                    matchCapacity = newCapacity;
                }

                {
                    PMCP_MODULE_SEARCH_MATCH match = &matches[matchCount];

                    memset(match, 0, sizeof(MCP_MODULE_SEARCH_MATCH));

                    match->ProcessId = processItem->ProcessId;
                    if (processItem->ProcessName)
                    {
                        PhReferenceObject(processItem->ProcessName);
                        match->ProcessName = processItem->ProcessName;
                    }

                    // Allocate new module info structure.
                    match->ModuleInfo = PhAllocate(sizeof(MCP_MODULE_INFO));
                    if (match->ModuleInfo)
                    {
                        memset(match->ModuleInfo, 0, sizeof(MCP_MODULE_INFO));
                        match->ModuleInfo->BaseAddress = moduleInfo->BaseAddress;
                        match->ModuleInfo->Size = moduleInfo->Size;
                        if (moduleInfo->FileName)
                        {
                            PhReferenceObject(moduleInfo->FileName);
                            match->ModuleInfo->FileName = moduleInfo->FileName;
                        }
                        if (moduleInfo->BaseName)
                        {
                            PhReferenceObject(moduleInfo->BaseName);
                            match->ModuleInfo->BaseName = moduleInfo->BaseName;
                        }
                        match->ModuleInfo->LoadCount = moduleInfo->LoadCount;
                        match->ModuleInfo->EntryPoint = moduleInfo->EntryPoint;
                    }

                    matchCount++;
                }
            }
        }

        McpFreeModuleList(&moduleList);
    }

    // Cleanup process items.
    for (i = 0; i < numberOfProcessItems; i++)
    {
        if (processItems[i])
            PhDereferenceObject(processItems[i]);
    }
    if (ProcessIdFilter)
        PhFree(processItems);
    else
        PhFree(processItems);

    SearchResult->Matches = matches;
    SearchResult->Count = matchCount;

    return STATUS_SUCCESS;
}
