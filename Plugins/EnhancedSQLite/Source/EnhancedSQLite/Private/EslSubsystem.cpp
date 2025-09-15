// Copyright 2025 devran. All Rights Reserved.

#include "EslSubsystem.h"
#include "Async/Async.h"
#include "GenericPlatform/GenericPlatformFile.h"
#include "HAL/PlatformFileManager.h"
#include "Misc/Paths.h"
#include "UObject/TextProperty.h"
#include "UObject/StrProperty.h"
#include "UObject/EnumProperty.h"

void UEslSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
}

void UEslSubsystem::Deinitialize()
{
    CloseDatabase();
    Super::Deinitialize();
}

FString UEslSubsystem::GetDefaultDatabasePath(const FString& DatabaseName)
{
    FString FileName = DatabaseName.EndsWith(TEXT(".db")) ? DatabaseName : DatabaseName + TEXT(".db");

    FString SavedDir = FPaths::ProjectSavedDir() + TEXT("ESL/");

    IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();
    if (!PlatformFile.DirectoryExists(*SavedDir))
        PlatformFile.CreateDirectoryTree(*SavedDir);

    return SavedDir + FileName;
}

bool UEslSubsystem::OpenDatabase(const FString& DatabasePath, bool bCreateIfNotExists)
{
    CloseDatabase();

    int flags = SQLITE_OPEN_READWRITE;
    if (bCreateIfNotExists)
        flags |= SQLITE_OPEN_CREATE;

    FString FullPath = FPaths::ConvertRelativePathToFull(DatabasePath);
    int Result = sqlite3_open_v2(TCHAR_TO_UTF8(*FullPath), &DatabaseHandle, flags, nullptr);

    return Result == SQLITE_OK;
}

void UEslSubsystem::CloseDatabase()
{
    if (!DatabaseHandle)
        UE_LOG(LogTemp, Warning, TEXT("ESL: Can't close database. There is no open database connection."));
    
	sqlite3_close(DatabaseHandle);
    DatabaseHandle = nullptr;
}

bool UEslSubsystem::DeleteDatabase(const FString& DatabasePath)
{
    CloseDatabase();

    FString FullPath = FPaths::ConvertRelativePathToFull(DatabasePath);

    IPlatformFile& PlatformFile = FPlatformFileManager::Get().GetPlatformFile();

    if (!PlatformFile.FileExists(*FullPath))
    {
        UE_LOG(LogTemp, Warning, TEXT("ESL: Cannot delete database - file does not exist: %s"), *FullPath);
        return false;
    }

    bool bSuccess = PlatformFile.DeleteFile(*FullPath);

    if (!bSuccess)
    {
        UE_LOG(LogTemp, Error, TEXT("ESL: Failed to delete database file: %s"), *FullPath);
    }

    return bSuccess;
}

FSQLiteQueryResult UEslSubsystem::ExecuteSQL(const FString& SQL, const TMap<FString, FString>& Parameters)
{
    return ExecuteStatementInternal(SQL, Parameters, false);
}

FSQLiteQueryResult UEslSubsystem::ExecuteQuery(const FString& SQL, const TMap<FString, FString>& Parameters)
{
    return ExecuteStatementInternal(SQL, Parameters, true);
}

bool UEslSubsystem::BeginTransaction()
{
    if (!DatabaseHandle)
    {
        UE_LOG(LogTemp, Warning, TEXT("ESL: Can't begin transaction. There is no open database connection."));
        return false;
    }

    if (bTransactionActive)
    {
        UE_LOG(LogTemp, Warning, TEXT("ESL: Can't begin transaction. There is already an active transaction."));
        return false;
    }

    FSQLiteQueryResult Result = ExecuteSQL(TEXT("BEGIN TRANSACTION;"), {});
    bTransactionActive = Result.bSuccess;
    return bTransactionActive;
}

bool UEslSubsystem::CommitTransaction()
{
    if (!DatabaseHandle)
    {
        UE_LOG(LogTemp, Warning, TEXT("ESL: Can't commit transaction. There is no open database connection."));
        return false;
    }

    if (!bTransactionActive)
    {
        UE_LOG(LogTemp, Warning, TEXT("ESL: Can't commit transaction. There is no active transaction."));
        return false;
    }

    FSQLiteQueryResult Result = ExecuteSQL(TEXT("COMMIT;"), {});
    bTransactionActive = !Result.bSuccess;
    return Result.bSuccess;
}

bool UEslSubsystem::RollbackTransaction()
{
    if (!DatabaseHandle)
    {
        UE_LOG(LogTemp, Warning, TEXT("ESL: Can't roll transaction back. There is no open database connection."));
        return false;
    }

    if (!bTransactionActive)
    {
        UE_LOG(LogTemp, Warning, TEXT("ESL: Can't roll transaction back. There is no active transaction."));
        return false;
    }

    FSQLiteQueryResult Result = ExecuteSQL(TEXT("ROLLBACK;"), {});
    bTransactionActive = !Result.bSuccess;
    return Result.bSuccess;
}

void UEslSubsystem::ExecuteQueryAsync(const FString& SQL, const TMap<FString, FString>& Parameters)
{
    if (!DatabaseHandle)
    {
        UE_LOG(LogTemp, Warning, TEXT("ESL: Can't execute query async. There is no open database connection."));
        return;
    }

    // Capture "this" as a weak pointer to avoid crashes if the subsystem is destroyed
    TWeakObjectPtr<UEslSubsystem> WeakThis = this;

    AsyncTask(ENamedThreads::AnyBackgroundThreadNormalTask, [WeakThis, SQL, Parameters]()
        {
            FSQLiteQueryResult Result;

            if (WeakThis.IsValid())
            {
                Result = WeakThis->ExecuteStatementInternal(SQL, Parameters, true);

                // Return to game thread to broadcast the result
                AsyncTask(ENamedThreads::GameThread, [WeakThis, Result]()
                    {
                        if (WeakThis.IsValid())
                        {
                            WeakThis->OnQueryCompleted.Broadcast(Result);
                        }
                    });
            }
        });
}

bool UEslSubsystem::DoesTableExist(const FString& TableName)
{
    if (!DatabaseHandle)
    {
        UE_LOG(LogTemp, Warning, TEXT("ESL: Can't check if table exists. There is no open database connection."));
        return false;
    }

    FString SQL = TEXT("SELECT name FROM sqlite_master WHERE type='table' AND name=:table_name;");
    TMap<FString, FString> Params;
    Params.Add(TEXT("table_name"), TableName);

    FSQLiteQueryResult Result = ExecuteQuery(SQL, Params);
    return Result.bSuccess && Result.Rows.Num() > 0;
}

bool UEslSubsystem::CreateTable(const FString& TableName, const TMap<FString, FString>& ColumnDefinitions, const TArray<FString>& PrimaryKeys)
{
    if (!DatabaseHandle)
    {
        UE_LOG(LogTemp, Warning, TEXT("ESL: Can't create table. There is no open database connection."));
        return false;
    }

    if (ColumnDefinitions.Num() == 0)
    {
        UE_LOG(LogTemp, Warning, TEXT("ESL: Can't create table. Empty column definition provided."));
        return false;
    }

    FString ColumnsSQL;
    for (const auto& Column : ColumnDefinitions)
    {
        if (!ColumnsSQL.IsEmpty())
            ColumnsSQL += TEXT(", ");

        // Escape column names
        ColumnsSQL += FString::Printf(TEXT("%s %s"), *EscapeSQLIdentifier(Column.Key), *Column.Value);
    }

    if (PrimaryKeys.Num() > 0)
    {
        ColumnsSQL += TEXT(", PRIMARY KEY (");
        for (int32 i = 0; i < PrimaryKeys.Num(); ++i)
        {
            if (i > 0)
                ColumnsSQL += TEXT(", ");

            // Escape primary key column names
            ColumnsSQL += EscapeSQLIdentifier(PrimaryKeys[i]);
        }
        ColumnsSQL += TEXT(")");
    }

    FString SQL = FString::Printf(TEXT("CREATE TABLE IF NOT EXISTS %s (%s);"), *EscapeSQLIdentifier(TableName), *ColumnsSQL);

    FSQLiteQueryResult Result = ExecuteSQL(SQL, {});
    return Result.bSuccess;
}

bool UEslSubsystem::DropTable(const FString& TableName)
{
    if (!DatabaseHandle)
    {
        UE_LOG(LogTemp, Warning, TEXT("ESL: Can't drop table. There is no open database connection."));
        return false;
    }

    if (!DoesTableExist(TableName))
    {
        UE_LOG(LogTemp, Warning, TEXT("ESL: Can't drop table. Table '%s' does not exist"), *TableName);
        return false;
    }

    FString EscapedTableName = EscapeSQLIdentifier(TableName);
    FString SQL = FString::Printf(TEXT("DROP TABLE IF EXISTS %s;"), *EscapedTableName);

    FSQLiteQueryResult Result = ExecuteSQL(SQL, TMap<FString, FString>());

    if (!Result.bSuccess)
    {
        UE_LOG(LogTemp, Error, TEXT("ESL: Failed to drop table '%s': %s"), *TableName, *Result.ErrorMessage);
    }

    return Result.bSuccess;
}

FSQLiteQueryResult UEslSubsystem::ExecuteStatementInternal(const FString& SQL, const TMap<FString, FString>& Parameters, bool bIsQuery)
{
    FSQLiteQueryResult Result;
    Result.bSuccess = false;

    if (!DatabaseHandle)
    {
        Result.ErrorMessage = TEXT("No open database connection.");
        return Result;
    }

    sqlite3_stmt* Statement = nullptr;
    const char* Tail = nullptr;
    int PrepareResult = sqlite3_prepare_v2(DatabaseHandle, TCHAR_TO_UTF8(*SQL), -1, &Statement, &Tail);

    if (PrepareResult != SQLITE_OK)
    {
        Result.ErrorMessage = FString(sqlite3_errmsg(DatabaseHandle));
        return Result;
    }

    if (!BindParameters(Statement, Parameters))
    {
        Result.ErrorMessage = TEXT("Failed to bind parameters.");
        sqlite3_finalize(Statement);
        return Result;
    }

    // Execute the statement
    if (bIsQuery)
    {
        // For SELECT queries
        while (sqlite3_step(Statement) == SQLITE_ROW)
        {
            FSQLiteRow Row;
            int ColumnCount = sqlite3_column_count(Statement);

            for (int i = 0; i < ColumnCount; i++)
            {
                FString ColumnName = UTF8_TO_TCHAR(sqlite3_column_name(Statement, i));
                FString Value;

                int ColumnType = sqlite3_column_type(Statement, i);
                switch (ColumnType)
                {
                case SQLITE_INTEGER:
                    Value = FString::Printf(TEXT("%lld"), sqlite3_column_int64(Statement, i));
                    break;
                case SQLITE_FLOAT:
                    Value = FString::Printf(TEXT("%f"), sqlite3_column_double(Statement, i));
                    break;
                case SQLITE_TEXT:
                    Value = UTF8_TO_TCHAR(reinterpret_cast<const char*>(sqlite3_column_text(Statement, i)));
                    break;
                case SQLITE_BLOB:
                    Value = TEXT("[BLOB]");
                    break;
                case SQLITE_NULL:
                    Value = TEXT("");
                    break;
                }

                Row.Columns.Add(ColumnName, Value);
            }

            Result.Rows.Add(Row);
        }
    }
    else
    {
        // For non-SELECT queries
        int StepResult = sqlite3_step(Statement);
        Result.bSuccess = (StepResult == SQLITE_DONE);

        if (!Result.bSuccess)
        {
            Result.ErrorMessage = FString(sqlite3_errmsg(DatabaseHandle));
        }
        else
        {
            Result.AffectedRows = sqlite3_changes(DatabaseHandle);
            Result.LastInsertedRowId = sqlite3_last_insert_rowid(DatabaseHandle);
        }
    }

    sqlite3_finalize(Statement);
    Result.bSuccess = true;
    return Result;
}

bool UEslSubsystem::BindParameters(sqlite3_stmt* Statement, const TMap<FString, FString>& Parameters)
{
    if (Parameters.Num() == 0)
        return true;

    bool bAllParamsBound = true;
    int ParamCount = sqlite3_bind_parameter_count(Statement);

    // Check if any required parameters are missing
    for (int i = 1; i <= ParamCount; i++)
    {
        const char* ParamName = sqlite3_bind_parameter_name(Statement, i);
        if (ParamName && ParamName[0] != '\0')
        {
            FString RequiredParam = UTF8_TO_TCHAR(ParamName);
            // Remove the leading ':' for comparison
            if (RequiredParam.StartsWith(TEXT(":")))
            {
                RequiredParam = RequiredParam.Mid(1);
            }

            if (!Parameters.Contains(RequiredParam) && !Parameters.Contains(TEXT(":") + RequiredParam))
            {
                UE_LOG(LogTemp, Warning, TEXT("ESL: Required parameter '%s' not provided"), *RequiredParam);
                bAllParamsBound = false;
            }
        }
    }

    // Bind the provided parameters
    for (const auto& Param : Parameters)
    {
        FString ParamName = Param.Key.StartsWith(":") ? Param.Key : FString::Printf(TEXT(":%s"), *Param.Key);
        int Index = sqlite3_bind_parameter_index(Statement, TCHAR_TO_UTF8(*ParamName));

        if (Index > 0)
        {
            sqlite3_bind_text(Statement, Index, TCHAR_TO_UTF8(*Param.Value), -1, SQLITE_TRANSIENT);
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("ESL: Parameter '%s' not found in statement"), *ParamName);
            bAllParamsBound = false;
        }
    }

    return bAllParamsBound;
}

int32 UEslSubsystem::GetTableRowCount(const FString& TableName)
{
    if (!DatabaseHandle)
    {
        UE_LOG(LogTemp, Warning, TEXT("ESL: Can't get table row count. There is no open database connection."));
        return -1;
    }

    if (!DoesTableExist(TableName))
    {
        UE_LOG(LogTemp, Warning, TEXT("ESL: Can't get table row count. Table '%s' does not exist"), *TableName);
        return -1;
    }

    FString SQL = FString::Printf(TEXT("SELECT COUNT(*) FROM \"%s\";"), *TableName.Replace(TEXT("\""), TEXT("\"\"")));

    FSQLiteQueryResult Result = ExecuteQuery(SQL, {});

    if (!Result.bSuccess || Result.Rows.Num() == 0)
        return -1;

    // Extract the count from the first column of the first row
    FString CountStr = Result.Rows[0].Columns.FindRef(TEXT("COUNT(*)"));
    if (CountStr.IsEmpty())
        // Some SQLite versions return with column name 'count(*)'
        CountStr = Result.Rows[0].Columns.FindRef(TEXT("count(*)"));

    if (CountStr.IsEmpty())
    {
        // If we still can't find it, just use the first column whatever it's called
        if (Result.Rows[0].Columns.Num() > 0)
            CountStr = Result.Rows[0].Columns.CreateIterator().Value();
        else
            return -1;
    }

    return FCString::Atoi(*CountStr);
}

bool UEslSubsystem::CreateTableFromStruct(const FString& TableName, UScriptStruct* StructType, const TArray<FString>& PrimaryKeys)
{
    if (!DatabaseHandle)
    {
        UE_LOG(LogTemp, Warning, TEXT("ESL: Can't create table from struct. There is no open database connection."));
        return false;
    }

    if (!StructType)
    {
        UE_LOG(LogTemp, Warning, TEXT("ESL: Can't create table from struct. Invalid struct type."));
        return false;
    }

    TMap<FString, FString> ColumnDefinitions;

    for (TFieldIterator<FProperty> PropIt(StructType); PropIt; ++PropIt)
    {
        FProperty* Property = *PropIt;
        if (Property)
        {
            FString PropertyName = Property->GetName();
            FString SQLiteType = GetSQLiteTypeFromProperty(Property);

            if (!SQLiteType.IsEmpty())
                ColumnDefinitions.Add(PropertyName, SQLiteType);
        }
    }

    return CreateTable(TableName, ColumnDefinitions, PrimaryKeys);
}

FString UEslSubsystem::GetSQLiteTypeFromProperty(FProperty* Property)
{
    if (!Property)
    {
        return TEXT("");
    }

    // Map UE property types to SQLite types
    if (Property->IsA<FBoolProperty>())
    {
        return TEXT("INTEGER"); // SQLite has no boolean, using INTEGER (0/1)
    }

    if (Property->IsA<FByteProperty>() ||
        Property->IsA<FInt8Property>() ||
        Property->IsA<FInt16Property>() ||
        Property->IsA<FIntProperty>() ||
        Property->IsA<FInt64Property>() ||
        Property->IsA<FUInt16Property>() ||
        Property->IsA<FUInt32Property>() ||
        Property->IsA<FUInt64Property>() ||
        Property->IsA<FEnumProperty>()) // Enums are stored as integers
    {
        return TEXT("INTEGER");
    }

    if (Property->IsA<FFloatProperty>() ||
        Property->IsA<FDoubleProperty>())
    {
        return TEXT("REAL");
    }

    if (Property->IsA<FStrProperty>() ||
        Property->IsA<FNameProperty>() ||
        Property->IsA<FTextProperty>())
    {
        return TEXT("TEXT");
    }

    if (Property->IsA<FStructProperty>())
    {
        // Serialize struct to JSON
        return TEXT("TEXT");
    }

    if (Property->IsA<FArrayProperty>() ||
        Property->IsA<FSetProperty>() ||
        Property->IsA<FMapProperty>())
    {
        // Serialize containers to JSON
        return TEXT("TEXT");
    }

    if (Property->IsA<FObjectProperty>() ||
        Property->IsA<FClassProperty>())
    {
        // Store references as string paths or IDs
        return TEXT("TEXT");
    }

    // For unknown types, default to BLOB
    return TEXT("BLOB");
}

FString UEslSubsystem::EscapeSQLIdentifier(const FString& Identifier)
{
    return TEXT("\"") + Identifier.Replace(TEXT("\""), TEXT("\"\"")) + TEXT("\"");
}
