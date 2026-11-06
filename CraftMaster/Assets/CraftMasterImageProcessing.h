//
//  CraftMasterImageProcessing.h
//  Shared, platform-neutral image geometry helpers used by CinterForge.
//
//  This header intentionally exposes a C ABI so Swift/Objective-C, desktop C++,
//  and future bindings can all call the same implementation without importing
//  CraftMaster's C++ types.
//

#ifndef __CraftMasterImageProcessing__
#define __CraftMasterImageProcessing__

#ifdef __cplusplus
extern "C" {
#endif


// Shared normalization contract. Platform code owns capture and OCR; this
// module owns geometric normalization. Coordinates are normalized,
// top-left-origin, in the source image's current orientation.
typedef struct MCTextObservation
{
    float left, top, right, bottom, confidence;
} MCTextObservation;

typedef struct MCCardNormalizeHints
{
    const MCTextObservation* textObservations;
    int textObservationCount;
    int hasRoughQuad;
    float roughQuadXY[8];
    float expectedWidthToHeight;
} MCCardNormalizeHints;

typedef struct MCCardNormalizeOptions
{
    float edgeSearchFraction;
    int refineEdges;
    int perspectiveCorrect;
    // Desktop-parity residual correction: projected OCR baselines first,
    // bounded image-line fallback second.
    int residualDeskew;
    // Proven Desktop-style connected background cleanup + final border mat.
    int cleanEdges;
    // Conservative connected-background trim/fill-to-canvas stage.
    int trim;
    int enhance;
} MCCardNormalizeOptions;

typedef struct MCCardNormalizeDiagnostics
{
    float roughQuadXY[8];
    float refinedQuadXY[8];
    float confidence;
    float geometryScore;
    float edgeScore;
    float residualRotationDegrees;
} MCCardNormalizeDiagnostics;

// Higher-level shared entry point for Desktop and mobile. A platform may pass
// its document-detector quad, OCR observations, or both. Geometry policy and
// the single final perspective render live here.
int MCNormalizeCardWithHintsRGBA8(
    const unsigned char* sourcePixels,
    int sourceWidth,
    int sourceHeight,
    int sourceRowBytes,
    const MCCardNormalizeHints* hints,
    const MCCardNormalizeOptions* options,
    unsigned char** outPixels,
    int* outWidth,
    int* outHeight,
    int* outRowBytes,
    MCCardNormalizeDiagnostics* outDiagnostics
);



// Swift-friendly shared entry point. textObservationData contains
// textObservationCount records of 9 normalized top-left-origin floats:
// left,top,right,bottom,confidence, baselineLeftX,baselineLeftY,
// baselineRightX,baselineRightY. Baseline values may be NaN when unavailable.
int MCNormalizeCardWithTextHintsRGBA8(
    const unsigned char* sourcePixels,
    int sourceWidth,
    int sourceHeight,
    int sourceRowBytes,
    const float* roughQuadXY,
    int hasRoughQuad,
    const float* textObservationData,
    int textObservationCount,
    float expectedWidthToHeight,
    float edgeSearchFraction,
    int residualDeskew,
    int cleanEdges,
    int trim,
    unsigned char** outPixels,
    int* outWidth,
    int* outHeight,
    int* outRowBytes,
    float* outRefinedQuadXY,
    float* outConfidence,
    float* outResidualRotationDegrees
);

// Normalizes a trading-card image from an RGBA8 source image.
//
// roughQuadXY contains 8 normalized, top-left-origin values in this order:
//   topLeft.x, topLeft.y,
//   topRight.x, topRight.y,
//   bottomRight.x, bottomRight.y,
//   bottomLeft.x, bottomLeft.y
//
// The function refines the supplied rough quadrilateral against physical image
// edges and performs exactly one bilinear perspective warp from the original
// pixels. The output is always portrait and uses expectedWidthToHeight.
//
// On success, *outPixels is allocated with malloc(). Release it with
// MCFreeImagePixels(). Returns 0 on success; non-zero means no destructive
// normalization was produced.
int MCNormalizeCardRGBA8(
    const unsigned char* sourcePixels,
    int sourceWidth,
    int sourceHeight,
    int sourceRowBytes,
    const float* roughQuadXY,
    float expectedWidthToHeight,
    float edgeSearchFraction,
    unsigned char** outPixels,
    int* outWidth,
    int* outHeight,
    int* outRowBytes,
    float* outRefinedQuadXY,
    float* outConfidence
);

void MCFreeImagePixels(unsigned char* pixels);

#ifdef __cplusplus
}
#endif

#endif
