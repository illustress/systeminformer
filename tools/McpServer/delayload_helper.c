/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 * Custom delay-load helper for SystemInformer.exe imports
 */

#include <ph.h>
#include <phbasesup.h>
#include <phutil.h>
#include <mapldr.h>

// Custom delay-load helper for SystemInformer.exe
// This prevents Windows from trying to load SystemInformer.exe at process startup
PVOID WINAPI __delayLoadHelper2(
    _In_ PIMAGE_DELAYLOAD_DESCRIPTOR DelayloadDescriptor,
    _In_ PIMAGE_THUNK_DATA ThunkAddress
    )
{
    PCSTR importDllName;
    PVOID procedureAddress = NULL;
    PVOID moduleHandle = NULL;
    PVOID* importHandle;
    PIMAGE_THUNK_DATA importEntry;
    PIMAGE_THUNK_DATA importTable;
    PIMAGE_THUNK_DATA importNameTable;
    WCHAR importDllNameBuffer[DOS_MAX_PATH_LENGTH] = L"";

    importDllName = PTR_ADD_OFFSET(NtCurrentImageBase(), DelayloadDescriptor->DllNameRVA);
    importHandle = PTR_ADD_OFFSET(NtCurrentImageBase(), DelayloadDescriptor->ModuleHandleRVA);
    importTable = PTR_ADD_OFFSET(NtCurrentImageBase(), DelayloadDescriptor->ImportAddressTableRVA);
    importNameTable = PTR_ADD_OFFSET(NtCurrentImageBase(), DelayloadDescriptor->ImportNameTableRVA);

    // Check if module is already loaded
    moduleHandle = InterlockedCompareExchangePointer(importHandle, NULL, NULL);
    
    if (!moduleHandle)
    {
        // Special handling for SystemInformer.exe - it's an executable with exports
        if (PhEqualBytesZ(importDllName, "SystemInformer.exe", FALSE))
        {
            PPH_STRING appDir = NULL;
            PPH_STRING fullPath = NULL;
            
            // Get the full path to McpServer.exe's directory
            appDir = PhGetApplicationDirectory();
            if (appDir)
            {
                PH_STRINGREF siExe = PH_STRINGREF_INIT(L"SystemInformer.exe");
                fullPath = PhGetApplicationDirectoryFileName(&siExe, FALSE);
                PhDereferenceObject(appDir);
            }
            
            if (fullPath)
            {
                // Try LoadLibraryEx first (as datafile to avoid running entry point)
                moduleHandle = LoadLibraryExW(PhGetString(fullPath), NULL, 
                    LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE);
                
                if (!moduleHandle)
                {
                    // Fallback to regular LoadLibrary
                    moduleHandle = LoadLibraryW(PhGetString(fullPath));
                }
                
                PhDereferenceObject(fullPath);
            }
            
            // If still not loaded, try just the filename (should be in same directory)
            if (!moduleHandle)
            {
                PhZeroExtendToUtf16Buffer(importDllName, strlen(importDllName), importDllNameBuffer);
                moduleHandle = PhLoadLibrary(importDllNameBuffer);
            }

            if (!moduleHandle)
            {
                // If loading fails, return NULL - delay-load will handle the failure
                return NULL;
            }

            // Store the handle
            InterlockedExchangePointer(importHandle, moduleHandle);
        }
        else
        {
            // Regular DLL loading
            PhZeroExtendToUtf16Buffer(importDllName, strlen(importDllName), importDllNameBuffer);

            if (!(moduleHandle = PhLoadLibrary(importDllNameBuffer)))
            {
                return NULL;
            }

            InterlockedExchangePointer(importHandle, moduleHandle);
        }
    }

    // Get the import entry
    importEntry = PTR_ADD_OFFSET(importNameTable, PTR_SUB_OFFSET(ThunkAddress, importTable));

    // Get procedure address
    if (IMAGE_SNAP_BY_ORDINAL(importEntry->u1.Ordinal))
    {
        USHORT procedureOrdinal = IMAGE_ORDINAL(importEntry->u1.Ordinal);
        procedureAddress = PhGetDllBaseProcedureAddress(moduleHandle, NULL, procedureOrdinal);
    }
    else
    {
        PIMAGE_IMPORT_BY_NAME importByName = PTR_ADD_OFFSET(NtCurrentImageBase(), importEntry->u1.AddressOfData);
        procedureAddress = PhGetDllBaseProcedureAddressWithHint(moduleHandle, importByName->Name, importByName->Hint);
    }

    if (!procedureAddress)
        return NULL;

    // Update the thunk with the procedure address
    InterlockedExchangePointer((PVOID)ThunkAddress, procedureAddress);

    return procedureAddress;
}

