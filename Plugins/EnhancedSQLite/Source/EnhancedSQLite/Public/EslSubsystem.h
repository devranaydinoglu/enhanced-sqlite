// Copyright 2025 devran. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "IncludeSQLite.h"
#include "EslSubsystem.generated.h"

USTRUCT(BlueprintType)
struct FSQLiteRow
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category = "Enhanced SQLite")
    TMap<FString, FString> Columns;
};

USTRUCT(BlueprintType)
struct FSQLiteQueryResult
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category = "Enhanced SQLite")
    bool bSuccess = false;

    UPROPERTY(BlueprintReadOnly, Category = "Enhanced SQLite")
    FString ErrorMessage;

    UPROPERTY(BlueprintReadOnly, Category = "Enhanced SQLite")
    TArray<FSQLiteRow> Rows;

    UPROPERTY(BlueprintReadOnly, Category = "Enhanced SQLite")
    int32 AffectedRows = 0;

    UPROPERTY(BlueprintReadOnly, Category = "Enhanced SQLite")
    int64 LastInsertedRowId = -1;
};

class FProperty;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnSQLiteQueryCompleted, const FSQLiteQueryResult&, Result);

UCLASS()
class ENHANCEDSQLITE_API UEslSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

private:
    sqlite3* DatabaseHandle = nullptr;
    bool bTransactionActive = false;

public:
    // Begin USubsystem interface
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;
    // End USubsystem interface

    /*
     * Get the default path to the database in the Saved/ESL folder.
     * @param DatabaseName Name of the database and database file (it should not include the .db extension).
     * @return Full path to the .db file.
     */
    UFUNCTION(BlueprintCallable, Category = "Enhanced SQLite")
    FString GetDefaultDatabasePath(const FString& DatabaseName);

    /*
     * Open a database connection. The connection is managed by ESL.
     * @param DatabasePath Path to the .db file.
     * @return Database opened.
     */
    UFUNCTION(BlueprintCallable, Category = "Enhanced SQLite")
    bool OpenDatabase(const FString& DatabasePath, bool bCreateIfNotExists = true);

    /*
     * Close the current database connection.
     */
    UFUNCTION(BlueprintCallable, Category = "Enhanced SQLite")
    void CloseDatabase();

    /*
     * Deletes a SQLite database file
     * @param DatabasePath Path to the database file to delete
     * @return Database deleted.
     */
    UFUNCTION(BlueprintCallable, Category = "Enhanced SQLite")
    bool DeleteDatabase(const FString& DatabasePath);

    /*
     * Execute a non-query SQL statement (INSERT, UPDATE, DELETE).
     * @param SQL SQL statement to execute.
     * @param Parameters Parameters of the SQL statement. Used for parameterized statements.
     * @return SQL results.
     */
    UFUNCTION(BlueprintCallable, Category = "Enhanced SQLite", meta = (AutoCreateRefTerm = "Parameters"))
    FSQLiteQueryResult ExecuteSQL(const FString& SQL, const TMap<FString, FString>& Parameters);

    /*
     * Execute a query SQL statement (SELECT).
     * @param SQL SQL statement to execute.
     * @param Parameters Parameters of the SQL statement. Used for parameterized statements.
     * @return Query results.
     */
    UFUNCTION(BlueprintCallable, Category = "Enhanced SQLite", meta = (AutoCreateRefTerm = "Parameters"))
    FSQLiteQueryResult ExecuteQuery(const FString& SQL, const TMap<FString, FString>& Parameters);

    /*
     * Begin a transaction. The transaction state is managed by ESL with a boolean. You should only have one transaction active at a time.
     * @return Transaction started.
     */
    UFUNCTION(BlueprintCallable, Category = "Enhanced SQLite")
    bool BeginTransaction();

    /*
     * Commit the current transaction.
     * @return Transaction committed.
     */
    UFUNCTION(BlueprintCallable, Category = "Enhanced SQLite")
    bool CommitTransaction();

    /*
     * Rollback the current transaction.
     * @return Transaction rolled back.
     */
    UFUNCTION(BlueprintCallable, Category = "Enhanced SQLite")
    bool RollbackTransaction();

    /*
     * Execute a query asynchronously.
     * @param SQL SQL statement to execute.
     * @param Parameters Parameters of the SQL statement. Used for parameterized statements.
     */
    UFUNCTION(BlueprintCallable, Category = "Enhanced SQLite", meta = (DisplayName = "Execute Query Async"))
    void ExecuteQueryAsync(const FString& SQL, const TMap<FString, FString>& Parameters);

    /*
     * Callback executed when an async query completes.
     */
    UPROPERTY(BlueprintAssignable, Category = "Enhanced SQLite")
    FOnSQLiteQueryCompleted OnQueryCompleted;

    /*
     * Check if a table exists.
     * @param TableName Name of the table to check.
     * @return Table exists.
     */
    UFUNCTION(BlueprintCallable, Category = "Enhanced SQLite")
    bool DoesTableExist(const FString& TableName);

    /*
     * Create a table based on the TMap schema.
     * @param TableName Name of the table to create.
     * @param ColumnDefinitions Column name and column data type mapping. Keys are the names of the columns and values are the data type + other characteristics of the column (e.g. NOT NULL).
	 * @param PrimaryKeys Primary keys of the table.
	 * @return Table created.
	 */
    UFUNCTION(BlueprintCallable, Category = "Enhanced SQLite")
    bool CreateTable(const FString& TableName, const TMap<FString, FString>& ColumnDefinitions, const TArray<FString>& PrimaryKeys);

    /*
     * Drops a table from the current database
     * @param TableName Name of the table to drop
     * @return Table dropped.
     */
    UFUNCTION(BlueprintCallable, Category = "Enhanced SQLite")
    bool DropTable(const FString& TableName);

    /*
     * Get the total number of rows in the given table.
     * @param TableName Name of the table to get row count of.
     * @return Total number of rows.
     */
    UFUNCTION(BlueprintCallable, Category = "Enhanced SQLite")
    int32 GetTableRowCount(const FString& TableName);

    /*
     * Create a table based on the struct schema. C++ only.
     * @param StructType Struct to create table based on.
     * @param PrimaryKeys Primary keys of the table.
     * @return Table created.
     */
    bool CreateTableFromStruct(const FString& TableName, UScriptStruct* StructType, const TArray<FString>& PrimaryKeys);

private:
    FSQLiteQueryResult ExecuteStatementInternal(const FString& SQL, const TMap<FString, FString>& Parameters, bool bIsQuery);
    bool BindParameters(sqlite3_stmt* Statement, const TMap<FString, FString>& Parameters);
    FString GetSQLiteTypeFromProperty(FProperty* Property);
    FString EscapeSQLIdentifier(const FString& Identifier);
};
