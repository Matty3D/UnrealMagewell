#include "MagewellMediaSource.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

FString UMagewellMediaSource::GetUrl() const
{
    // Resolve locally each time the plate opens. Multi-User sends the plate action,
    // so the operator and target can use the same asset with different local inputs.
    const FString Required = RequiredNodeId.TrimStartAndEnd();
    if (!Required.IsEmpty())
    {
        FString Local;
        FParse::Value(FCommandLine::Get(), TEXT("dc_node="), Local);
        if (!Required.Equals(Local, ESearchCase::IgnoreCase))
        {
            return bFallbackToColourBars ? TEXT("magewell://bars-node") : TEXT("magewell://idle");
        }
    }
    if (Input == EMagewellMediaInput::ColourBars) return TEXT("magewell://bars");
    return bFallbackToColourBars ? TEXT("magewell://sdi") : TEXT("magewell://sdi-only");
}

bool UMagewellMediaSource::Validate() const
{
    return Input == EMagewellMediaInput::SDI || Input == EMagewellMediaInput::ColourBars;
}

FName UMagewellMediaSource::GetDesiredPlayerName() const
{
    return TEXT("MagewellDirect");
}
