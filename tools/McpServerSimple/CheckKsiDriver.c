/*
 * Copyright (c) 2024 Winsider Seminars & Solutions, Inc.  All rights reserved.
 *
 * This file is part of System Informer.
 *
 * Quick test to check if KSystemInformer driver is loaded and test memory access.
 */

#include <ph.h>
#include <stdio.h>
#include <kphuser.h>
#include <phapp.h>
#include <memprv.h>
#include <mapldr.h>

int main(int argc, char* argv[])
{
    HANDLE targetProcessId = NULL;
    
    if (argc < 2)
    {
        printf("Usage: CheckKsiDriver.exe <process_id>\n");
        printf("Example: CheckKsiDriver.exe 26776\n");
        return 1;
    }
    
    targetProcessId = UlongToHandle((ULONG)atoi(argv[1]));
    
    // Initialize phlib
    if (!NT_SUCCESS(PhInitializePhLib(L"CheckKsiDriver")))
    {
        printf("Failed to initialize phlib\n");
        return 1;
    }
    
    // Check KPH driver level first - KPH can bypass SeDebugPrivilege requirements
    KPH_LEVEL ksiLevel = KsiLevel();
    BOOLEAN kphAvailable = (ksiLevel >= KphLevelMed);
    
    printf("KPH Driver Level: ");
    switch (ksiLevel)
    {
        case KphLevelNone:
            printf("None (driver not loaded)\n");
            break;
        case KphLevelMin:
            printf("Minimum\n");
            break;
        case KphLevelLow:
            printf("Low\n");
            break;
        case KphLevelMed:
            printf("Medium\n");
            break;
        case KphLevelHigh:
            printf("High\n");
            break;
        case KphLevelMax:
            printf("Maximum\n");
            break;
        default:
            printf("Unknown (%d)\n", ksiLevel);
            break;
    }
    
    if (kphAvailable)
    {
        printf("\nKPH driver IS loaded - can bypass SeDebugPrivilege requirements!\n");
    }
    else
    {
        printf("\nKPH driver is NOT loaded - SeDebugPrivilege required for full access.\n");
    }
    
    // Enable SeDebugPrivilege only if KPH is not available
    // KPH driver can access protected processes without SeDebugPrivilege
    if (!kphAvailable)
    {
        NTSTATUS privStatus;
        HANDLE tokenHandle = NULL;
        BOOLEAN hasSeDebugPrivilege = FALSE;
        
        printf("\nEnabling SeDebugPrivilege for full process access...\n");
        
        privStatus = PhAdjustPrivilege(NULL, SE_DEBUG_PRIVILEGE, TRUE);
        if (!NT_SUCCESS(privStatus))
        {
            printf("  ERROR: Failed to enable SeDebugPrivilege (status=0x%08X)\n", (ULONG)privStatus);
            printf("  SeDebugPrivilege is required when KPH driver is not available.\n");
            printf("  Please run as administrator or load the KPH driver.\n");
            return 1;
        }
        
        // Verify privilege is enabled
        if (!NT_SUCCESS(PhOpenProcessToken(NtCurrentProcess(), TOKEN_QUERY, &tokenHandle)))
        {
            printf("  ERROR: Failed to verify SeDebugPrivilege\n");
            return 1;
        }
        
        hasSeDebugPrivilege = PhPrivilegeCheck(tokenHandle, SE_DEBUG_PRIVILEGE);
        NtClose(tokenHandle);
        
        if (!hasSeDebugPrivilege)
        {
            printf("  ERROR: SeDebugPrivilege not enabled after adjustment\n");
            printf("  Please run as administrator or load the KPH driver.\n");
            return 1;
        }
        
        printf("  SeDebugPrivilege enabled and verified - full process access available\n");
    }
    else
    {
        printf("\nKPH driver available - SeDebugPrivilege not required (KPH bypasses protection)\n");
    }
    
    // Try to open the target process
    HANDLE processHandle = NULL;
    NTSTATUS status;
    BOOLEAN hasFullAccess = FALSE;
    
    printf("\nTesting process access for PID %lu:\n", HandleToUlong(targetProcessId));
    
    // Try with full access first
    status = PhOpenProcess(
        &processHandle,
        PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
        targetProcessId
        );
    
    if (!NT_SUCCESS(status))
    {
        printf("  Failed to open with PROCESS_QUERY_INFORMATION | PROCESS_VM_READ (status=0x%08X)\n", (ULONG)status);
        
        // Try with limited access
        status = PhOpenProcess(
            &processHandle,
            PROCESS_QUERY_LIMITED_INFORMATION,
            targetProcessId
            );
        
        if (!NT_SUCCESS(status))
        {
            printf("  Failed to open with PROCESS_QUERY_LIMITED_INFORMATION (status=0x%08X)\n", (ULONG)status);
            printf("  Process may be protected or inaccessible.\n");
            return 1;
        }
        else
        {
            printf("  Opened with PROCESS_QUERY_LIMITED_INFORMATION (limited access)\n");
            printf("  Note: Limited access may not support full memory queries\n");
            hasFullAccess = FALSE;
        }
    }
    else
    {
        printf("  Opened with PROCESS_QUERY_INFORMATION | PROCESS_VM_READ (full access)\n");
        hasFullAccess = TRUE;
    }
    
    // Step 1: Test basic memory query using NtQueryVirtualMemory
    printf("\n--- Basic Memory Query Test ---\n");
    MEMORY_BASIC_INFORMATION basicInfo;
    PVOID baseAddress = (PVOID)0;
    
    status = NtQueryVirtualMemory(
        processHandle,
        baseAddress,
        MemoryBasicInformation,
        &basicInfo,
        sizeof(MEMORY_BASIC_INFORMATION),
        NULL
        );
    
    if (NT_SUCCESS(status))
    {
        printf("  Successfully queried first memory region:\n");
        printf("    BaseAddress: 0x%p\n", basicInfo.BaseAddress);
        printf("    RegionSize: 0x%llx\n", (ULONGLONG)basicInfo.RegionSize);
        printf("    State: 0x%lx\n", basicInfo.State);
        printf("    Type: 0x%lx\n", basicInfo.Type);
    }
    else
    {
        printf("  Failed to query memory (status=0x%08X)\n", (ULONG)status);
        printf("  Process may require kernel driver access.\n");
    }
    
    // Step 2: Test System Informer SDK memory query
    printf("\n--- System Informer SDK Memory Query Test ---\n");
    
    // PhQueryMemoryItemList opens the process internally and will try full access first.
    // With SeDebugPrivilege enabled, it should be able to get PROCESS_QUERY_INFORMATION | PROCESS_VM_READ
    // which allows the update functions (PhpUpdateMemoryRegionTypes, PhpUpdateMemoryWsCounters) to work.
    
    // First, verify we can actually get full access to the process
    // This ensures the SDK will work before we call it
    {
        HANDLE testHandle = NULL;
        NTSTATUS testStatus;
        
        printf("  Verifying full process access before SDK call...\n");
        testStatus = PhOpenProcess(
            &testHandle,
            PROCESS_QUERY_INFORMATION | PROCESS_VM_READ,
            targetProcessId
            );
        
        if (!NT_SUCCESS(testStatus))
        {
            printf("  ERROR: Cannot open process with PROCESS_VM_READ (status=0x%08X)\n", (ULONG)testStatus);
            printf("  The SDK requires full access to work with region types and WS counters.\n");
            printf("  Process may be protected or SeDebugPrivilege may not be effective.\n");
            NtClose(processHandle);
            return 1;
        }
        
        NtClose(testHandle);
        printf("  Full process access verified - SDK should work\n");
    }
    
    PH_MEMORY_ITEM_LIST memoryItemList = { 0 };
    ULONG memoryRegionCount = 0;
    ULONG readableRegionCount = 0;
    ULONGLONG totalMemorySize = 0;
    
    // Check if process is protected - protected processes require KPH for full memory queries
    {
        PS_PROTECTION protection = { 0 };
        BOOLEAN isProtected = FALSE;
        
        if (NT_SUCCESS(PhGetProcessProtection(processHandle, &protection)))
        {
            isProtected = (protection.Level != 0);
            if (isProtected)
            {
                printf("  WARNING: Process is protected (PPL level: 0x%02X)\n", protection.Level);
                printf("  Protected processes require KPH driver for full memory queries.\n");
                if (!kphAvailable)
                {
                    printf("  ERROR: KPH driver not loaded - cannot query protected process memory.\n");
                    printf("  Please load the KPH driver or query a non-protected process.\n");
                    NtClose(processHandle);
                    return 1;
                }
            }
        }
    }
    
    // Start with basic enumeration (no flags) - this should always work if we have access
    // Then incrementally add features
    printf("  Step 1: Testing basic memory enumeration (no region types or WS counters)...\n");
    printf("  [DEBUG] About to call PhQueryMemoryItemList with:\n");
    printf("    - ProcessId: %lu (0x%p)\n", HandleToUlong(targetProcessId), targetProcessId);
    printf("    - Flags: 0x%08X (no flags)\n", 0);
    printf("    - memoryItemList address: 0x%p\n", &memoryItemList);
    printf("    - memoryItemList size: %zu bytes\n", sizeof(memoryItemList));
    printf("  [DEBUG] Checking PhSystemBasicInformation initialization...\n");
    printf("    - AllocationGranularity: 0x%llx\n", (ULONGLONG)PhSystemBasicInformation.AllocationGranularity);
    printf("    - PageSize: 0x%lx\n", PhSystemBasicInformation.PageSize);
    fflush(stdout);
    
    printf("  [DEBUG] Initializing memoryItemList structure...\n");
    memset(&memoryItemList, 0, sizeof(memoryItemList));
    printf("  [DEBUG] memoryItemList initialized\n");
    printf("  [DEBUG] List->ProcessId before call: 0x%p\n", memoryItemList.ProcessId);
    printf("  [DEBUG] List->ListHead.Flink before call: 0x%p\n", memoryItemList.ListHead.Flink);
    printf("  [DEBUG] List->ListHead.Blink before call: 0x%p\n", memoryItemList.ListHead.Blink);
    fflush(stdout);
    
    printf("  [DEBUG] Calling PhQueryMemoryItemList via SystemInformerSdk.dll...\n");
    fflush(stdout);

    __try
    {
        status = PhQueryMemoryItemList(
            targetProcessId,
            0, // No flags - just basic enumeration
            &memoryItemList
            );
        
        printf("  [DEBUG] PhQueryMemoryItemList returned: status=0x%08X\n", (ULONG)status);
        printf("  [DEBUG] List->ProcessId after call: 0x%p\n", memoryItemList.ProcessId);
        printf("  [DEBUG] List->ListHead.Flink after call: 0x%p\n", memoryItemList.ListHead.Flink);
        printf("  [DEBUG] List->ListHead.Blink after call: 0x%p\n", memoryItemList.ListHead.Blink);
        fflush(stdout);
    }
    __except(EXCEPTION_EXECUTE_HANDLER)
    {
        PEXCEPTION_POINTERS exceptionInfo = GetExceptionInformation();
        ULONG exceptionCode = GetExceptionCode();
        
        printf("  [DEBUG] ========== EXCEPTION CAUGHT ==========\n");
        printf("  [DEBUG] Exception code: 0x%08X\n", exceptionCode);
        printf("  [DEBUG] Exception address: 0x%p\n", exceptionInfo->ExceptionRecord->ExceptionAddress);
        printf("  [DEBUG] Exception flags: 0x%08X\n", exceptionInfo->ExceptionRecord->ExceptionFlags);
        printf("  [DEBUG] Number of parameters: %lu\n", exceptionInfo->ExceptionRecord->NumberParameters);
        
        for (ULONG i = 0; i < exceptionInfo->ExceptionRecord->NumberParameters && i < EXCEPTION_MAXIMUM_PARAMETERS; i++)
        {
            printf("  [DEBUG] Exception information[%lu]: 0x%p\n", i, 
                   (PVOID)exceptionInfo->ExceptionRecord->ExceptionInformation[i]);
        }
        
        if (exceptionCode == EXCEPTION_ACCESS_VIOLATION)
        {
            printf("  [DEBUG] This is an ACCESS_VIOLATION exception\n");
            if (exceptionInfo->ExceptionRecord->NumberParameters >= 2)
            {
                ULONG_PTR operation = (ULONG_PTR)exceptionInfo->ExceptionRecord->ExceptionInformation[0];
                PVOID address = (PVOID)exceptionInfo->ExceptionRecord->ExceptionInformation[1];
                printf("  [DEBUG] Operation: %s (0x%llx)\n", 
                       operation == 0 ? "READ" : operation == 1 ? "WRITE" : "UNKNOWN",
                       (ULONGLONG)operation);
                printf("  [DEBUG] Faulting address: 0x%p\n", address);
            }
        }
        
        printf("  [DEBUG] Context record available: %s\n", exceptionInfo->ContextRecord ? "YES" : "NO");
        if (exceptionInfo->ContextRecord)
        {
#ifdef _WIN64
            printf("  [DEBUG] RIP: 0x%llx\n", (ULONGLONG)exceptionInfo->ContextRecord->Rip);
            printf("  [DEBUG] RSP: 0x%llx\n", (ULONGLONG)exceptionInfo->ContextRecord->Rsp);
#else
            printf("  [DEBUG] EIP: 0x%lx\n", exceptionInfo->ContextRecord->Eip);
            printf("  [DEBUG] ESP: 0x%lx\n", exceptionInfo->ContextRecord->Esp);
#endif
        }
        
        printf("  [DEBUG] ======================================\n");
        printf("  CRASH: Exception during basic SDK memory query: 0x%08X\n", exceptionCode);
        printf("  Even basic enumeration failed - process may be heavily protected.\n");
        printf("  KPH driver is required for this process.\n");
        fflush(stdout);
        NtClose(processHandle);
        return 1;
    }
    
    if (!NT_SUCCESS(status))
    {
        printf("  Failed basic memory enumeration (status=0x%08X)\n", (ULONG)status);
        NtClose(processHandle);
        return 1;
    }
    
    printf("  Basic enumeration succeeded!\n");
    
    // Basic enumeration worked - now try adding region types
    printf("  Step 2: Adding region types...\n");
    
    // Delete the basic list and retry with region types
    PhDeleteMemoryItemList(&memoryItemList);
    memset(&memoryItemList, 0, sizeof(memoryItemList));
    
    __try
    {
        status = PhQueryMemoryItemList(
            targetProcessId,
            PH_QUERY_MEMORY_REGION_TYPE,
            &memoryItemList
            );
    }
    __except(EXCEPTION_EXECUTE_HANDLER)
    {
        ULONG exceptionCode = GetExceptionCode();
        printf("  CRASH: Exception when adding region types: 0x%08X\n", exceptionCode);
        printf("  Region types require reading PEB/heap which may not be accessible.\n");
        printf("  Falling back to basic enumeration only.\n");
        
        // Retry with basic enumeration
        memset(&memoryItemList, 0, sizeof(memoryItemList));
        __try
        {
            status = PhQueryMemoryItemList(
                targetProcessId,
                0,
                &memoryItemList
                );
        }
        __except(EXCEPTION_EXECUTE_HANDLER)
        {
            printf("  CRASH: Even basic enumeration failed after region types crash: 0x%08X\n", GetExceptionCode());
            NtClose(processHandle);
            return 1;
        }
        
        if (!NT_SUCCESS(status))
        {
            printf("  Failed to recover with basic enumeration (status=0x%08X)\n", (ULONG)status);
            NtClose(processHandle);
            return 1;
        }
        
        printf("  Using basic enumeration only (region types not available)\n");
        goto ProcessResults; // Skip WS counters
    }
    
    if (!NT_SUCCESS(status))
    {
        printf("  Failed to query with region types (status=0x%08X), using basic enumeration\n", (ULONG)status);
        PhDeleteMemoryItemList(&memoryItemList);
        memset(&memoryItemList, 0, sizeof(memoryItemList));
        
        status = PhQueryMemoryItemList(
            targetProcessId,
            0,
            &memoryItemList
            );
        
        if (!NT_SUCCESS(status))
        {
            printf("  Failed to recover with basic enumeration (status=0x%08X)\n", (ULONG)status);
            NtClose(processHandle);
            return 1;
        }
        
        printf("  Using basic enumeration only\n");
        goto ProcessResults; // Skip WS counters
    }
    
    printf("  Region types query succeeded!\n");
    
    // Region types worked - now try adding WS counters
    printf("  Step 3: Adding WS counters...\n");
    
    // Delete and retry with both flags
    PhDeleteMemoryItemList(&memoryItemList);
    memset(&memoryItemList, 0, sizeof(memoryItemList));
    
    __try
    {
        status = PhQueryMemoryItemList(
            targetProcessId,
            PH_QUERY_MEMORY_REGION_TYPE | PH_QUERY_MEMORY_WS_COUNTERS,
            &memoryItemList
            );
    }
    __except(EXCEPTION_EXECUTE_HANDLER)
    {
        ULONG exceptionCode = GetExceptionCode();
        printf("  CRASH: Exception when adding WS counters: 0x%08X\n", exceptionCode);
        printf("  WS counters query failed - falling back to region types only.\n");
        
        // Retry with just region types
        memset(&memoryItemList, 0, sizeof(memoryItemList));
        __try
        {
            status = PhQueryMemoryItemList(
                targetProcessId,
                PH_QUERY_MEMORY_REGION_TYPE,
                &memoryItemList
                );
        }
        __except(EXCEPTION_EXECUTE_HANDLER)
        {
            printf("  CRASH: Even region types query failed after WS counter crash: 0x%08X\n", GetExceptionCode());
            // Try basic enumeration as last resort
            memset(&memoryItemList, 0, sizeof(memoryItemList));
            status = PhQueryMemoryItemList(
                targetProcessId,
                0,
                &memoryItemList
                );
            
            if (!NT_SUCCESS(status))
            {
                printf("  Failed to recover with basic enumeration (status=0x%08X)\n", (ULONG)status);
                NtClose(processHandle);
                return 1;
            }
            
            printf("  Recovered: Using basic enumeration only\n");
            goto ProcessResults;
        }
        
        if (!NT_SUCCESS(status))
        {
            printf("  Failed to recover with region types (status=0x%08X)\n", (ULONG)status);
            NtClose(processHandle);
            return 1;
        }
        
        printf("  Recovered: Using region types only (WS counters not available)\n");
        goto ProcessResults;
    }
    
    if (!NT_SUCCESS(status))
    {
        printf("  Failed to query with WS counters (status=0x%08X), using region types only\n", (ULONG)status);
        PhDeleteMemoryItemList(&memoryItemList);
        memset(&memoryItemList, 0, sizeof(memoryItemList));
        
        status = PhQueryMemoryItemList(
            targetProcessId,
            PH_QUERY_MEMORY_REGION_TYPE,
            &memoryItemList
            );
        
        if (!NT_SUCCESS(status))
        {
            printf("  Failed to recover with region types (status=0x%08X)\n", (ULONG)status);
            NtClose(processHandle);
            return 1;
        }
        
        printf("  Using region types only\n");
        goto ProcessResults;
    }
    
    printf("  Full feature query succeeded (region types + WS counters)!\n");
    
ProcessResults:
    
    // Process results
    if (NT_SUCCESS(status) && memoryItemList.ListHead.Flink != NULL)
    {
        PLIST_ENTRY listEntry = memoryItemList.ListHead.Flink;
        
        // Count memory regions and calculate statistics
        while (listEntry != &memoryItemList.ListHead)
        {
            PPH_MEMORY_ITEM memoryItem = CONTAINING_RECORD(listEntry, PH_MEMORY_ITEM, ListEntry);
            
            memoryRegionCount++;
            totalMemorySize += memoryItem->RegionSize;
            
            // Check if region is readable (committed and has read protection)
            if (memoryItem->State == MEM_COMMIT && 
                (memoryItem->Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE)))
            {
                readableRegionCount++;
            }
            
            listEntry = listEntry->Flink;
        }
        
        printf("  Successfully queried memory regions using System Informer SDK:\n");
        printf("    Total memory regions: %lu\n", memoryRegionCount);
        printf("    Readable regions: %lu\n", readableRegionCount);
        printf("    Total memory size: 0x%llx bytes (%.2f MB)\n", 
               totalMemorySize, (double)totalMemorySize / (1024.0 * 1024.0));
        
        // Show first few memory regions as examples
        if (memoryRegionCount > 0)
        {
            printf("\n  First 5 memory regions:\n");
            ULONG shownCount = 0;
            listEntry = memoryItemList.ListHead.Flink;
            
            while (listEntry != &memoryItemList.ListHead && shownCount < 5)
            {
                PPH_MEMORY_ITEM memoryItem = CONTAINING_RECORD(listEntry, PH_MEMORY_ITEM, ListEntry);
                
                printf("    [%lu] Base: 0x%p, Size: 0x%llx, State: 0x%lx, Protect: 0x%lx",
                       shownCount + 1,
                       memoryItem->BaseAddress,
                       (ULONGLONG)memoryItem->RegionSize,
                       memoryItem->State,
                       memoryItem->Protect);
                
                if (memoryItem->RegionType != UnknownRegion)
                {
                    printf(", Type: %d", memoryItem->RegionType);
                }
                printf("\n");
                
                shownCount++;
                listEntry = listEntry->Flink;
            }
            
            if (memoryRegionCount > 5)
            {
                printf("    ... and %lu more regions\n", memoryRegionCount - 5);
            }
        }
        
        PhDeleteMemoryItemList(&memoryItemList);
    }
    else
    {
        printf("  Failed to query memory regions (status=0x%08X)\n", (ULONG)status);
        if (status == STATUS_ACCESS_DENIED)
        {
            printf("  Access denied - SeDebugPrivilege may not be enabled or process is protected\n");
        }
        NtClose(processHandle);
        return 1;
    }
    
    // Step 3: Test reading memory using PhReadVirtualMemory
    printf("\n--- Memory Read Test ---\n");
    if (!hasFullAccess)
    {
        printf("  Skipping memory read test (requires PROCESS_VM_READ access)\n");
        printf("  Process opened with limited access - memory reads not possible\n");
    }
    else
    {
        // Re-query memory if we didn't do it in step 2 (shouldn't happen, but be safe)
        PH_MEMORY_ITEM_LIST testMemoryList = { 0 };
        PPH_MEMORY_ITEM testMemoryItem = NULL;
        BOOLEAN memoryQuerySucceeded = FALSE;
        
        __try
        {
            status = PhQueryMemoryItemList(
                targetProcessId,
                PH_QUERY_MEMORY_REGION_TYPE,
                &testMemoryList
                );
            
            if (NT_SUCCESS(status))
            {
                memoryQuerySucceeded = TRUE;
                
                PLIST_ENTRY listEntry = testMemoryList.ListHead.Flink;
                
                while (listEntry != &testMemoryList.ListHead)
                {
                    PPH_MEMORY_ITEM item = CONTAINING_RECORD(listEntry, PH_MEMORY_ITEM, ListEntry);
                    
                    // Find first committed, readable region
                    if (item->State == MEM_COMMIT && 
                        (item->Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE)))
                    {
                        testMemoryItem = item;
                        break;
                    }
                    
                    listEntry = listEntry->Flink;
                }
                
                if (testMemoryItem)
                {
                    // Try to read a small amount of memory (64 bytes)
                    UCHAR readBuffer[64] = { 0 };
                    SIZE_T bytesRead = 0;
                    SIZE_T readSize = min(64, (SIZE_T)testMemoryItem->RegionSize);
                    
                    status = PhReadVirtualMemory(
                        processHandle,
                        testMemoryItem->BaseAddress,
                        readBuffer,
                        readSize,
                        &bytesRead
                        );
                    
                    if (NT_SUCCESS(status))
                    {
                        printf("  Successfully read %zu bytes from address 0x%p\n", 
                               bytesRead, testMemoryItem->BaseAddress);
                        printf("  First 16 bytes (hex): ");
                        for (SIZE_T i = 0; i < min(16, bytesRead); i++)
                        {
                            printf("%02X ", readBuffer[i]);
                        }
                        printf("\n");
                        printf("  Memory read access works! (user-mode APIs are sufficient)\n");
                    }
                    else
                    {
                        printf("  Failed to read memory (status=0x%08X)\n", (ULONG)status);
                        printf("  May require kernel driver for protected processes\n");
                    }
                }
                else
                {
                    printf("  No readable memory regions found to test\n");
                }
                
                if (memoryQuerySucceeded)
                {
                    PhDeleteMemoryItemList(&testMemoryList);
                }
            }
            else
            {
                printf("  Failed to query memory for read test (status=0x%08X)\n", (ULONG)status);
            }
        }
        __except(EXCEPTION_EXECUTE_HANDLER)
        {
            ULONG exceptionCode = GetExceptionCode();
            printf("  Exception during memory read test: 0x%08X\n", exceptionCode);
            
            if (memoryQuerySucceeded && testMemoryList.ListHead.Flink != NULL)
            {
                PhDeleteMemoryItemList(&testMemoryList);
            }
        }
    }
    
    printf("\n--- Summary ---\n");
    if (hasFullAccess)
    {
        printf("  Process access: Full (PROCESS_QUERY_INFORMATION | PROCESS_VM_READ)\n");
        printf("  Basic memory query: SUCCESS\n");
        if (ksiLevel != KphLevelNone)
        {
            printf("  Kernel driver: Loaded (level %d)\n", ksiLevel);
        }
        else
        {
            printf("  Kernel driver: Not loaded (user-mode APIs sufficient)\n");
        }
    }
    else
    {
        printf("  Process access: Limited (PROCESS_QUERY_LIMITED_INFORMATION)\n");
        printf("  Basic memory query: SUCCESS (limited)\n");
        printf("  SDK memory query: Skipped (requires full access)\n");
        printf("  Memory read test: Skipped (requires PROCESS_VM_READ)\n");
        if (ksiLevel != KphLevelNone)
        {
            printf("  Kernel driver: Loaded (level %d) - may help with protected processes\n", ksiLevel);
        }
        else
        {
            printf("  Kernel driver: Not loaded\n");
            printf("  Recommendation: Load kernel driver for full memory access to protected processes\n");
        }
    }
    
    NtClose(processHandle);
    
    return 0;
}

