#include "Bc7Encoder.h"

#include <algorithm>
#include <cfloat>
#include <cmath>
#include <memory>
#include <mutex>
#include <utility>

namespace WallpaperEngine::Editor::Bc7 {
namespace {
    // the quality parameter as the codec receives it (the float 0.05 widened) and what the codec derives from it below
    // 0.5
    constexpr double QUALITY = static_cast<double> (0.05f);
    constexpr double PARTITION_SEARCH = (1.0 / 16.0) > ((QUALITY * 2.0) / 0.5) ? (1.0 / 16.0) : ((QUALITY * 2.0) / 0.5);
    constexpr double ERROR_THRESHOLD = 256.0 * (1.0 - ((QUALITY * 2.0) / 0.5));

    constexpr int MAX_PARTITIONS = 64;
    constexpr int MAX_SUBSETS = 3;

    enum class Parity { None, Shared, Both };

    struct Mode {
	int number;
	bool alpha;
	int partitionBits;
	int vectorBits;
	Parity parity;
	int subsets;
	int indexBits;

	[[nodiscard]] int dimension () const { return alpha ? 4 : 3; }
	[[nodiscard]] int componentBits () const { return vectorBits / dimension (); }
	[[nodiscard]] int endpointBits () const { return componentBits () + (parity == Parity::None ? 0 : 1); }
	[[nodiscard]] int clusters () const { return 1 << indexBits; }
    };

    // the order the original tries them in (6 first); modes 4 and 5 (separate alpha and rotation) are not in its mode
    // mask
    constexpr Mode MODES[] = {
	{ 6, true, 0, 28, Parity::Both, 1, 4 },    { 3, false, 6, 21, Parity::Both, 2, 2 },
	{ 1, false, 6, 18, Parity::Shared, 2, 3 }, { 0, false, 4, 12, Parity::Both, 3, 3 },
	{ 2, false, 6, 15, Parity::None, 3, 2 },   { 7, true, 6, 20, Parity::Both, 2, 2 },
    };

    constexpr const char* PARTITIONS_2[64] = {
	"0011001100110011", "0001000100010001", "0111011101110111", "0001001100110111", "0000000100010011",
	"0011011101111111", "0001001101111111", "0000000100110111", "0000000000010011", "0011011111111111",
	"0000000101111111", "0000000000010111", "0001011111111111", "0000000011111111", "0000111111111111",
	"0000000000001111", "0000100011101111", "0111000100000000", "0000000010001110", "0111001100010000",
	"0011000100000000", "0000100011001110", "0000000010001100", "0111001100110001", "0011000100010000",
	"0000100010001100", "0110011001100110", "0011011001101100", "0001011111101000", "0000111111110000",
	"0111000110001110", "0011100110011100", "0101010101010101", "0000111100001111", "0101101001011010",
	"0011001111001100", "0011110000111100", "0101010110101010", "0110100101101001", "0101101010100101",
	"0111001111001110", "0001001111001000", "0011001001001100", "0011101111011100", "0110100110010110",
	"0011110011000011", "0110011010011001", "0000011001100000", "0100111001000000", "0010011100100000",
	"0000001001110010", "0000010011100100", "0110110010010011", "0011011011001001", "0110001110011100",
	"0011100111000110", "0110110011001001", "0110001100111001", "0111111010000001", "0001100011100111",
	"0000111100110011", "0011001111110000", "0010001011101110", "0100010001110111",
    };

    constexpr const char* PARTITIONS_3[64] = {
	"0011001102212222", "0001001122112221", "0000200122112211", "0222002200110111", "0000000011221122",
	"0011001100220022", "0022002211111111", "0011001122112211", "0000000011112222", "0000111111112222",
	"0000111122222222", "0012001200120012", "0112011201120112", "0122012201220122", "0011011211221222",
	"0011200122002220", "0001001101121122", "0111001120012200", "0000112211221122", "0022002200221111",
	"0111011102220222", "0001000122212221", "0000001101220122", "0000110022102210", "0122012200110000",
	"0012001211222222", "0110122112210110", "0000011012211221", "0022110211020022", "0110011020022222",
	"0011012201220011", "0000200022112221", "0000000211221222", "0222002200120011", "0011001200220222",
	"0120012001200120", "0000111122220000", "0120120120120120", "0120201212010120", "0011220011220011",
	"0011112222000011", "0101010122222222", "0000000021212121", "0022112200221122", "0022001100220011",
	"0220122102201221", "0101222222220101", "0000212121212121", "0101010101012222", "0222011102220111",
	"0002111200021112", "0000211221122112", "0222011101110222", "0002111211120002", "0110011001102222",
	"0000000021122112", "0110011022222222", "0022001100110022", "0022112211220022", "0000000000002112",
	"0002000100020001", "0222122202221222", "0101222222222222", "0111201122012220",
    };

    // the pixels that store one index bit less (the anchors): the first pixel of subset 0 is always the first of the
    // block, the first pixel of the other subsets are listed here
    constexpr uint8_t ANCHORS_2[64] = {
	15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 15, 2,  8, 2,  2, 8,
	8,  15, 2,  8,  2,  2,  8,  8,  2,  2,  15, 15, 6,  8,  2,  8,  15, 15, 2, 8,  2, 2,
	2,  15, 15, 6,  6,  2,  6,  8,  15, 15, 2,  2,  15, 15, 15, 15, 15, 2,  2, 15,
    };

    constexpr uint8_t ANCHORS_3[64][2] = {
	{ 3, 15 }, { 3, 8 },   { 15, 8 }, { 15, 3 },  { 8, 15 }, { 3, 15 },  { 15, 3 },  { 15, 8 },
	{ 8, 15 }, { 8, 15 },  { 6, 15 }, { 6, 15 },  { 6, 15 }, { 5, 15 },  { 3, 15 },  { 3, 8 },
	{ 3, 15 }, { 3, 8 },   { 8, 15 }, { 15, 3 },  { 3, 15 }, { 3, 8 },   { 6, 15 },  { 10, 8 },
	{ 5, 3 },  { 8, 15 },  { 8, 6 },  { 6, 10 },  { 8, 15 }, { 5, 15 },  { 15, 10 }, { 15, 8 },
	{ 8, 15 }, { 15, 3 },  { 3, 15 }, { 5, 10 },  { 6, 10 }, { 10, 8 },  { 8, 9 },   { 15, 10 },
	{ 15, 6 }, { 3, 15 },  { 15, 8 }, { 5, 15 },  { 15, 3 }, { 15, 6 },  { 15, 6 },  { 15, 8 },
	{ 3, 15 }, { 15, 3 },  { 5, 15 }, { 5, 15 },  { 5, 15 }, { 8, 15 },  { 5, 15 },  { 10, 15 },
	{ 5, 15 }, { 10, 15 }, { 8, 15 }, { 13, 15 }, { 15, 3 }, { 12, 15 }, { 3, 15 },  { 3, 8 },
    };

    // the weights of the index steps, in 64ths
    constexpr int WEIGHTS_2[4] = { 0, 21, 43, 64 };
    constexpr int WEIGHTS_3[8] = { 0, 9, 18, 27, 37, 46, 55, 64 };
    constexpr int WEIGHTS_4[16] = { 0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64 };

    double rampWeight (const int indexBits, const int i) {
	const int sixtyFourths = indexBits == 2 ? WEIGHTS_2[i] : indexBits == 3 ? WEIGHTS_3[i] : WEIGHTS_4[i];

	return static_cast<double> (sixtyFourths) / 64.0;
    }

    double expand (const int bits, const int value) {
	return static_cast<double> ((value << (8 - bits)) | (value >> (2 * bits - 8)));
    }

    void buildRamp (const int bits, const int indexBits, const int low, const int high, double (&ramp)[16]) {
	const double from = expand (bits, low);
	const double to = expand (bits, high);

	for (int i = 0; i < (1 << indexBits); i++) {
	    ramp[i] = std::floor (from + rampWeight (indexBits, i) * (to - from) + 0.5);
	}
    }

    // For every value 0..255 and parity of the two endpoints the endpoints and index step that reproduce the value
    // exactly (error 0), or the nearest value that has some (error = the squared distance)
    struct SinglePoint {
	int16_t endpoints[256][2][2][16][2];
	double error[256][2][2][16];
    };

    void clearSinglePoint (SinglePoint& table) {
	for (int value = 0; value < 256; value++) {
	    for (int first = 0; first < 2; first++) {
		for (int second = 0; second < 2; second++) {
		    for (int i = 0; i < 16; i++) {
			table.endpoints[value][first][second][i][0] = -1;
			table.error[value][first][second][i] = DBL_MAX;
		    }
		}
	    }
	}
    }

    void fillExactSinglePoint (SinglePoint& table, const int indexBits, const int bits) {
	const int clusters = 1 << indexBits;
	const int values = 1 << bits;
	double ramp[16];

	for (int low = 0; low < values; low++) {
	    for (int high = 0; high < values; high++) {
		buildRamp (bits, indexBits, low, high, ramp);

		for (int i = 0; i < clusters; i++) {
		    const int value = static_cast<int> (ramp[i]);

		    table.endpoints[value][low & 1][high & 1][i][0] = static_cast<int16_t> (low);
		    table.endpoints[value][low & 1][high & 1][i][1] = static_cast<int16_t> (high);
		    table.error[value][low & 1][high & 1][i] = 0.0;
		}
	    }
	}
    }

    void fillNearestSinglePoint (SinglePoint& table, const int value, const int first, const int second, const int i) {
	int distance = 1;

	for (; distance < 256; distance++) {
	    if ((value - distance >= 0 && table.error[value - distance][first][second][i] == 0)
		|| (value + distance < 256 && table.error[value + distance][first][second][i] == 0)) {
		break;
	    }
	}

	int source = -1;

	if (value - distance >= 0 && table.error[value - distance][first][second][i] == 0) {
	    source = value - distance;
	} else if (value + distance < 256 && table.error[value + distance][first][second][i] == 0) {
	    source = value + distance;
	}

	if (source >= 0) {
	    table.endpoints[value][first][second][i][0] = table.endpoints[source][first][second][i][0];
	    table.endpoints[value][first][second][i][1] = table.endpoints[source][first][second][i][1];
	}

	table.error[value][first][second][i] = static_cast<double> (distance) * distance;
    }

    std::unique_ptr<SinglePoint> buildSinglePoint (const int indexBits, const int bits) {
	auto table = std::make_unique<SinglePoint> ();
	const int clusters = 1 << indexBits;

	clearSinglePoint (*table);
	fillExactSinglePoint (*table, indexBits, bits);

	for (int value = 0; value < 256; value++) {
	    for (int first = 0; first < 2; first++) {
		for (int second = 0; second < 2; second++) {
		    for (int i = 0; i < clusters; i++) {
			if (table->endpoints[value][first][second][i][0] < 0) {
			    fillNearestSinglePoint (*table, value, first, second, i);
			}
		    }
		}
	    }
	}

	return table;
    }

    // built on first use: only six combinations of index and endpoint bits occur
    const SinglePoint& singlePoint (const int indexBits, const int bits) {
	static std::unique_ptr<SinglePoint> tables[3][4];
	static std::once_flag built[3][4];

	std::call_once (built[indexBits - 2][bits - 5], [&] {
	    tables[indexBits - 2][bits - 5] = buildSinglePoint (indexBits, bits);
	});

	return *tables[indexBits - 2][bits - 5];
    }

    int parityCombinations (const Parity parity) {
	return parity == Parity::None ? 1 : parity == Parity::Shared ? 2 : 4;
    }

    void parityOf (const Parity parity, const int n, int& first, int& second) {
	first = parity == Parity::None ? 0 : parity == Parity::Shared ? n : n >> 1;
	second = parity == Parity::None ? 0 : parity == Parity::Shared ? n : n & 1;
    }

    int subsetOf (const int subsets, const int partition, const int pixel) {
	if (subsets == 1) {
	    return 0;
	}

	return (subsets == 2 ? PARTITIONS_2[partition][pixel] : PARTITIONS_3[partition][pixel]) - '0';
    }

    void anchorsOf (const int subsets, const int partition, int (&anchors)[3]) {
	anchors[0] = 0;
	anchors[1] = subsets == 2 ? ANCHORS_2[partition] : subsets == 3 ? ANCHORS_3[partition][0] : 0;
	anchors[2] = subsets == 3 ? ANCHORS_3[partition][1] : 0;
    }

    struct Subsets {
	double points[MAX_SUBSETS][16][4];
	int count[MAX_SUBSETS];
    };

    void split (const double (&in)[16][4], const Mode& mode, const int partition, Subsets& out) {
	const int dimension = mode.dimension ();

	for (int& count : out.count) {
	    count = 0;
	}

	for (int i = 0; i < 16; i++) {
	    const int subset = subsetOf (mode.subsets, partition, i);

	    for (int c = 0; c < dimension; c++) {
		out.points[subset][out.count[subset]][c] = in[i][c];
	    }

	    if (dimension < 4) {
		out.points[subset][out.count[subset]][dimension] = 0.0;
	    }

	    out.count[subset]++;
	}
    }

    // ---- sorting: the order of equal values is the one the original's C runtime leaves, which decides between equal
    // partitions and clusters. A different sort picks other blocks.

    struct Ranked {
	double value;
	int index;
    };

    int compareRanked (const Ranked& a, const Ranked& b) {
	if (a.value - b.value > 0) {
	    return 1;
	}

	if (a.value - b.value < 0) {
	    return -1;
	}

	return 0;
    }

    void sortSmall (Ranked* low, Ranked* high) {
	while (high > low) {
	    Ranked* largest = low;

	    for (Ranked* p = low + 1; p <= high; p++) {
		if (compareRanked (*p, *largest) > 0) {
		    largest = p;
		}
	    }

	    std::swap (*largest, *high);
	    high--;
	}
    }

    void medianOfThree (Ranked* low, Ranked* mid, Ranked* high) {
	if (compareRanked (*low, *mid) > 0) {
	    std::swap (*low, *mid);
	}

	if (compareRanked (*low, *high) > 0) {
	    std::swap (*low, *high);
	}

	if (compareRanked (*mid, *high) > 0) {
	    std::swap (*mid, *high);
	}
    }

    struct Partition {
	Ranked* fromLow;
	Ranked* fromHigh;
    };

    Partition partition (Ranked* low, Ranked* high, Ranked* mid) {
	Ranked* fromLow = low;
	Ranked* fromHigh = high;

	for (;;) {
	    if (mid > fromLow) {
		do {
		    fromLow++;
		} while (fromLow < mid && compareRanked (*fromLow, *mid) <= 0);
	    }

	    if (mid <= fromLow) {
		do {
		    fromLow++;
		} while (fromLow <= high && compareRanked (*fromLow, *mid) <= 0);
	    }

	    do {
		fromHigh--;
	    } while (fromHigh > mid && compareRanked (*fromHigh, *mid) > 0);

	    if (fromHigh < fromLow) {
		break;
	    }

	    std::swap (*fromLow, *fromHigh);

	    if (mid == fromHigh) {
		mid = fromLow;
	    }
	}

	fromHigh++;

	if (mid < fromHigh) {
	    do {
		fromHigh--;
	    } while (fromHigh > mid && compareRanked (*fromHigh, *mid) == 0);
	}

	if (mid >= fromHigh) {
	    do {
		fromHigh--;
	    } while (fromHigh > low && compareRanked (*fromHigh, *mid) == 0);
	}

	return { fromLow, fromHigh };
    }

    // the C runtime's quicksort (the order of equal values depends on it): the larger part waits on a stack, the
    // smaller one is sorted next
    void msvcSort (Ranked* base, const size_t count) {
	Ranked* lowStack[30] {};
	Ranked* highStack[30] {};
	int top = 0;

	if (count < 2) {
	    return;
	}

	Ranked* low = base;
	Ranked* high = base + (count - 1);

	for (;;) {
	    const size_t size = static_cast<size_t> (high - low) + 1;

	    if (size <= 8) {
		sortSmall (low, high);
	    } else {
		Ranked* mid = low + size / 2;

		medianOfThree (low, mid, high);

		const Partition split = partition (low, high, mid);

		if (split.fromHigh - low >= high - split.fromLow) {
		    if (low < split.fromHigh) {
			lowStack[top] = low;
			highStack[top] = split.fromHigh;
			top++;
		    }

		    if (split.fromLow < high) {
			low = split.fromLow;
			continue;
		    }
		} else {
		    if (split.fromLow < high) {
			lowStack[top] = split.fromLow;
			highStack[top] = high;
			top++;
		    }

		    if (low < split.fromHigh) {
			high = split.fromHigh;
			continue;
		    }
		}
	    }

	    if (--top < 0) {
		return;
	    }

	    low = lowStack[top];
	    high = highStack[top];
	}
    }

    void sortOrder (const double* values, const int count, int* order) {
	Ranked ranked[MAX_PARTITIONS];

	for (int i = 0; i < count; i++) {
	    ranked[i].index = i;
	    ranked[i].value = values[i];
	}

	msvcSort (ranked, static_cast<size_t> (count));

	for (int i = 0; i < count; i++) {
	    order[i] = ranked[i].index;
	}
    }

    double totalError (const double (*a)[4], const double (*b)[4], const int count, const int dimension) {
	double sum = 0;

	for (int i = 0; i < count; i++) {
	    for (int j = 0; j < dimension; j++) {
		sum += (a[i][j] - b[i][j]) * (a[i][j] - b[i][j]);
	    }
	}

	return sum;
    }

    // the eigenvector of the largest eigenvalue, by squaring the matrix (8 squarings, 3 rounds, like the original's 20
    // iteration setup)
    void principalDirection (const double (&cov)[4][4], double (&vector)[4], const int dimension) {
	constexpr int SQUARINGS = 8;
	constexpr int ROUNDS = 3;
	double c[2][4][4];
	int current = 0;

	for (int i = 0; i < dimension; i++) {
	    for (int j = 0; j < dimension; j++) {
		c[0][i][j] = cov[i][j];
	    }
	}

	for (int round = 0; round < ROUNDS; round++) {
	    double largest = 0;

	    for (int i = 0; i < dimension; i++) {
		largest = c[current][i][i] > largest ? c[current][i][i] : largest;
	    }

	    if (largest <= 0) {
		return;
	    }

	    for (int i = 0; i < dimension; i++) {
		for (int j = 0; j < dimension; j++) {
		    c[current][i][j] /= largest;
		}
	    }

	    for (int m = 0; m < SQUARINGS; m++) {
		for (int i = 0; i < dimension; i++) {
		    for (int j = 0; j < dimension; j++) {
			double sum = 0;

			for (int k = 0; k < dimension; k++) {
			    sum += c[current][i][k] * c[current][k][j];
			}

			c[1 - current][i][j] = sum;
		    }
		}

		current = 1 - current;
	    }
	}

	double largest = 0;
	int row = 0;

	for (int i = 0; i < dimension; i++) {
	    row = c[current][i][i] > largest ? i : row;
	    largest = c[current][i][i] > largest ? c[current][i][i] : largest;
	}

	double length = 0;

	for (int i = 0; i < dimension; i++) {
	    length += c[current][row][i] * c[current][row][i];
	    vector[i] = c[current][row][i];
	}

	length = std::sqrt (length);

	if (length <= 0) {
	    return;
	}

	for (int i = 0; i < dimension; i++) {
	    vector[i] /= length;
	}
    }

    // the projections scaled to 0..clusters-1 and rounded, the rounding errors then spread so that the sum of the
    // errors is smallest
    void roundProjections (const double* projected, const int clusters, const int count, int* index) {
	double scaled[16];
	double rounded[16];
	Ranked remainder[16];
	double mean = 0.0;
	double squares = 0;

	double low = projected[0];
	double high = projected[0];

	for (int i = 1; i < count; i++) {
	    low = low < projected[i] ? low : projected[i];
	    high = high > projected[i] ? high : projected[i];
	}

	if (high == low) {
	    for (int i = 0; i < count; i++) {
		index[i] = 0;
	    }

	    return;
	}

	const double scale = (clusters - 1) / (high - low);

	for (int i = 0; i < count; i++) {
	    scaled[i] = projected[i] * scale;
	    rounded[i] = std::floor (scaled[i] + 0.5 - low * scale);
	    index[i] = static_cast<int> (rounded[i]);
	    remainder[i].value = scaled[i] - rounded[i] - low * scale;
	    remainder[i].index = i;
	    mean += remainder[i].value;
	    squares += remainder[i].value * remainder[i].value;
	}

	if (count * squares - mean * mean >= static_cast<double> (count - 1) / 4 / 2) {
	    mean /= static_cast<double> (count);

	    for (int i = 0; i < count; i++) {
		remainder[i].value -= mean;
	    }

	    msvcSort (remainder, static_cast<size_t> (count));

	    for (int i = 0; i < count; i++) {
		remainder[i].value -= (2. * static_cast<double> (i) + 1 - static_cast<double> (count)) / 2.
		    / static_cast<double> (count);
	    }

	    double running = 0.;
	    double smallest = 0.;
	    int cut = -1;

	    for (int i = 0; i < count; i++) {
		running += remainder[i].value;

		if (running < smallest) {
		    smallest = running;
		    cut = i;
		}
	    }

	    cut = (cut + 1) % count;

	    for (int i = cut; i < count; i++) {
		index[remainder[i].index]++;
	    }
	}

	int smallest = index[0];

	for (int i = 1; i < count; i++) {
	    smallest = smallest < index[i] ? smallest : index[i];
	}

	for (int i = 0; i < count; i++) {
	    index[i] -= smallest;
	}
    }

    void centerData (
	const double (*data)[4], const int count, const int dimension, double (&centered)[16][4], double (&mean)[4]
    ) {
	for (int i = 0; i < count; i++) {
	    for (int j = 0; j < dimension; j++) {
		centered[i][j] = data[i][j];
	    }
	}

	for (int i = 0; i < dimension; i++) {
	    mean[i] = 0;

	    for (int k = 0; k < count; k++) {
		mean[i] += centered[k][i];
	    }
	}

	if (count != 0) {
	    for (int i = 0; i < dimension; i++) {
		mean[i] /= static_cast<double> (count);

		for (int k = 0; k < count; k++) {
		    centered[k][i] -= mean[i];
		}
	    }
	}
    }

    double covariance (const double (&centered)[16][4], const int count, const int dimension, double (&cov)[4][4]) {
	for (int i = 0; i < dimension; i++) {
	    for (int j = 0; j <= i; j++) {
		cov[i][j] = 0;

		for (int k = 0; k < count; k++) {
		    cov[i][j] += centered[k][i] * centered[k][j];
		}
	    }
	}

	for (int i = 0; i < dimension; i++) {
	    for (int j = i + 1; j < dimension; j++) {
		cov[i][j] = cov[j][i];
	    }
	}

	double trace = 0;

	for (int j = 0; j < dimension; j++) {
	    trace += cov[j][j];
	}

	return trace;
    }

    void project (
	const double (&centered)[16][4], const double (&direction)[4], const int count, const int dimension,
	double (&projected)[16]
    ) {
	for (int k = 0; k < count; k++) {
	    projected[k] = 0;

	    for (int i = 0; i < dimension; i++) {
		projected[k] += centered[k][i] * direction[i];
	    }
	}
    }

    void sumIndices (const int* index, const int count, double& s, double& t) {
	s = t = 0;

	for (int k = 0; k < count; k++) {
	    s += index[k];
	    t += static_cast<double> (index[k]) * index[k];
	}
    }

    double accumulateDirection (
	const double (&centered)[16][4], const int* index, const int count, const int dimension, double (&direction)[4]
    ) {
	double length = 0;

	for (int j = 0; j < dimension; j++) {
	    direction[j] = 0;

	    for (int k = 0; k < count; k++) {
		direction[j] += centered[k][j] * index[k];
	    }

	    length += direction[j] * direction[j];
	}

	return length;
    }

    void inverseSpread (double& s, double& t, const int count) {
	s /= static_cast<double> (count);
	t = t - s * s * static_cast<double> (count);
	t = (t == 0 ? 0. : 1 / t);
    }

    bool regroupByProjection (
	const double (&projected)[16], const double s, const double t, const int clusters, const int count, int* index
    ) {
	int order[16];
	int regrouped[16];

	sortOrder (projected, count, order);

	int cluster = 0;

	for (int j = 0; j < count; j++) {
	    while (projected[order[j]] > (cluster + 0.5 - s) * t && cluster < clusters - 1) {
		cluster++;
	    }

	    regrouped[order[j]] = cluster;
	}

	bool done = true;

	for (int j = 0; j < count; j++) {
	    done = done && regrouped[j] == index[j];
	    index[j] = regrouped[j];
	}

	return done;
    }

    void refineIndices (
	const double (&centered)[16][4], const int count, const int clusters, int* index, const int dimension,
	double (&direction)[4], double (&projected)[16], int& tryTwo
    ) {
	bool done;
	double s;
	double t;

	do {
	    sumIndices (index, count, s, t);

	    double length = accumulateDirection (centered, index, count, dimension, direction);

	    inverseSpread (s, t, count);
	    length = std::sqrt (length);
	    t *= length;

	    if (length != 0) {
		for (int j = 0; j < dimension; j++) {
		    direction[j] /= length;
		}
	    }

	    project (centered, direction, count, dimension, projected);
	    done = regroupByProjection (projected, s, t, clusters, count, index);
	} while (!done && tryTwo--);
    }

    // The index (0..clusters-1) of each pixel of a subset along its principal direction, the error of the line they
    // give
    double quantise (const double (*data)[4], const int count, const int clusters, int* index, const int dimension) {
	constexpr int MAX_TRY = 200;
	int firstRound[16] = {};
	int tryTwo = 50;
	double centered[16][4];
	double mean[4];
	double cov[4][4];
	double projected[16];
	double direction[4] = {};
	double out[16][4];
	double s;
	double t;

	centerData (data, count, dimension, centered, mean);
	t = covariance (centered, count, dimension, cov);

	if (t < (1. / 256.) || count == 0) {
	    for (int i = 0; i < count; i++) {
		index[i] = 0;
	    }

	    return 0.;
	}

	principalDirection (cov, direction, dimension);
	project (centered, direction, count, dimension, projected);

	for (int round = 0; round < MAX_TRY; round++) {
	    if (round) {
		refineIndices (centered, count, clusters, index, dimension, direction, projected, tryTwo);

		if (round == 1) {
		    for (int j = 0; j < count; j++) {
			firstRound[j] = index[j];
		    }
		} else if (std::equal (firstRound, firstRound + count, index)) {
		    break;
		}
	    }

	    roundProjections (projected, clusters, count, index);
	}

	sumIndices (index, count, s, t);
	accumulateDirection (centered, index, count, dimension, direction);
	inverseSpread (s, t, count);

	for (int i = 0; i < count; i++) {
	    for (int j = 0; j < dimension; j++) {
		out[i][j] = mean[j] + direction[j] * t * (index[i] - s);
	    }
	}

	return totalError (data, out, count, dimension);
    }

    // the stored value (0..2^bits-1 with the given parity as lowest bit, when parity is used) at or below `value`
    int findFloor (const double value, const int bits, const int useParity, int odd) {
	int low = 0;
	int high = 1 << (bits - useParity);

	odd = useParity ? odd : 0;

	while (high - low > 1) {
	    const int middle = (low + high) / 2;

	    if (value >= expand (bits, (middle << useParity) + odd)) {
		low = middle;
	    } else {
		high = middle;
	    }
	}

	return (low << useParity) + odd;
    }

    void collapseIndices (int* index, const int count) {
	int smallest = index[0];
	int largest = index[0];

	for (int k = 1; k < count; k++) {
	    smallest = smallest < index[k] ? smallest : index[k];
	    largest = largest > index[k] ? largest : index[k];
	}

	int divisor = 1;

	for (int d = 2; d <= largest - smallest; d++) {
	    int k = 0;

	    for (; k < count; k++) {
		if ((index[k] - smallest) % d != 0) {
		    break;
		}
	    }

	    if (k >= count) {
		divisor = d;
	    }
	}

	for (int k = 0; k < count; k++) {
	    index[k] = (index[k] - smallest) / divisor;
	}
    }

    struct ParityRange {
	int firstFrom = 0;
	int firstTo = 2;
	int secondFrom = 0;
	int secondTo = 2;
    };

    struct ChannelPick {
	double error = DBL_MAX;
	int first = 0;
	int second = 0;
	int value = 0;
    };

    struct ClusterFit {
	double total = 0;
	int first[4] = {};
	int second[4] = {};
	int nearest[4] = {};
    };

    ParityRange parityRange (const Parity parity, const int combination) {
	ParityRange range;

	if (parity == Parity::None) {
	    return range;
	}

	int firstParity;
	int secondParity;

	parityOf (parity, combination, firstParity, secondParity);

	return { firstParity, firstParity + 1, secondParity, secondParity + 1 };
    }

    ChannelPick
    pickChannel (const SinglePoint& table, const double point, const int cluster, const ParityRange& range) {
	ChannelPick best;
	const int floorValue = static_cast<int> (std::floor (point));
	const int ceilValue = static_cast<int> (std::ceil (point));

	for (int t1 = range.firstFrom; t1 < range.firstTo; t1++) {
	    for (int t2 = range.secondFrom; t2 < range.secondTo; t2++) {
		int chosen;

		if (table.error[floorValue][t1][t2][cluster] > table.error[ceilValue][t1][t2][cluster]) {
		    chosen = ceilValue;
		} else if (table.error[floorValue][t1][t2][cluster] < table.error[ceilValue][t1][t2][cluster]) {
		    chosen = floorValue;
		} else {
		    chosen = static_cast<int> (std::floor (point + 0.5));
		}

		const double e = table.error[chosen][t1][t2][cluster];
		const double candidate = e + 2 * std::sqrt (e) * std::fabs (static_cast<double> (chosen) - point)
		    + (chosen - point) * (chosen - point);

		if (candidate < best.error) {
		    best = { candidate, t1, t2, chosen };
		}
	    }
	}

	return best;
    }

    ClusterFit fitCluster (
	const SinglePoint& table, const double (&point)[4], const int cluster, const ParityRange& range,
	const int dimension
    ) {
	ClusterFit fit;

	for (int j = 0; j < dimension; j++) {
	    const ChannelPick pick = pickChannel (table, point[j], cluster, range);

	    fit.total += pick.error;
	    fit.first[j] = pick.first;
	    fit.second[j] = pick.second;
	    fit.nearest[j] = pick.value;
	}

	return fit;
    }

    // The endpoints and index step that come nearest to one colour, the same for every pixel; the squared error times
    // the pixel count. `point` is the colour, `single` what the chosen ramp gives for it.
    double quantiseSinglePoint (
	const double (&point)[4], const int count, int* index, double (&single)[4], int (&endpoints)[2][4],
	const int indexBits, const int bits, const Parity parity, const int dimension
    ) {
	const SinglePoint& table = singlePoint (indexBits, bits);
	const int clusters = 1 << indexBits;
	double bestError = DBL_MAX;
	double bestOfCombinations = DBL_MAX;
	int step = 0;
	int bestStep = 0;
	int found[2][4] = {};

	for (int combination = 0; combination < parityCombinations (parity); combination++) {
	    const ParityRange range = parityRange (parity, combination);

	    for (int i = 0; i < clusters; i++) {
		const ClusterFit fit = fitCluster (table, point, i, range, dimension);

		if (fit.total < bestOfCombinations) {
		    step = i;

		    for (int j = 0; j < dimension; j++) {
			found[0][j] = table.endpoints[fit.nearest[j]][fit.first[j]][fit.second[j]][i][0];
			found[1][j] = table.endpoints[fit.nearest[j]][fit.first[j]][fit.second[j]][i][1];
		    }

		    bestOfCombinations = fit.total;
		}

		if (bestOfCombinations == 0) {
		    break;
		}
	    }

	    if (bestOfCombinations < bestError) {
		bestStep = step;

		for (int j = 0; j < dimension; j++) {
		    endpoints[0][j] = found[0][j];
		    endpoints[1][j] = found[1][j];
		}

		bestError = bestOfCombinations;
	    }

	    if (bestError == 0) {
		break;
	    }
	}

	for (int i = 0; i < count; i++) {
	    index[i] = bestStep;
	}

	for (int j = 0; j < dimension; j++) {
	    double ramp[16];

	    buildRamp (bits, indexBits, endpoints[0][j], endpoints[1][j], ramp);
	    single[j] = ramp[bestStep];
	}

	return bestError * count;
    }

    // Better endpoints for the pixels of a subset (the pixels are given indices already, `index` is improved in place),
    // the error of the result. `size` is the width of the endpoint search around the least squares fit.
    class EndpointShaker {
    public:
	EndpointShaker (
	    const double (*data)[4], const int count, int* index, int (&endpointCode)[2][4], const int size,
	    const Mode& mode
	) :
	    data (data), count (count), index (index), endpointCode (endpointCode), size (size),
	    dimension (mode.dimension ()), maxBits (mode.endpointBits ()), parity (mode.parity),
	    usePar (mode.parity != Parity::None), indexBits (mode.indexBits), clusters (mode.clusters ()),
	    last (mode.clusters () - 1) { }

	double run () {
	    int tries = 8;
	    bool done;

	    for (int k = 0; k < count; k++) {
		working[k] = index[k];
	    }

	    measureData ();

	    do {
		collapseIndices (working, count);

		int largestIndex = 0;

		for (int i = 0; i < count; i++) {
		    largestIndex = largestIndex > working[i] ? largestIndex : working[i];
		}

		if (largestIndex == 0) {
		    return singlePoint ();
		}

		int bestP = -1;
		int bestQ = -1;

		searchClusterings (largestIndex, bestP, bestQ);

		int regrouped[16];
		const double resultError = regroup (regrouped);
		bool change = false;

		for (int k = 0; k < count; k++) {
		    change = change || (working[k] * bestQ + bestP != regrouped[k]);
		}

		const bool better = resultError < bestError;

		if (better) {
		    for (int k = 0; k < count; k++) {
			index[k] = working[k] = regrouped[k];

			for (int j = 0; j < dimension; j++) {
			    endpointCode[0][j] = endpoints[0][j];
			    endpointCode[1][j] = endpoints[1][j];
			}
		    }

		    bestError = resultError;
		}

		done = !(change && better);
	    } while (!done && tries--);

	    return bestError;
	}

    private:
	const double (*data)[4];
	const int count;
	int* index;
	int (&endpointCode)[2][4];
	const int size;
	const int dimension;
	const int maxBits;
	const Parity parity;
	const int usePar;
	const int indexBits;
	const int clusters;
	const int last;
	double mean[4] {};
	int working[16] {};
	double bestError = DBL_MAX;
	int endpoints[2][4] = {};
	double single[4] {};
	bool allSame = true;

	void measureData () {
	    for (int i = 1; i < count; i++) {
		for (int j = 0; j < dimension; j++) {
		    allSame = allSame && data[0][j] == data[i][j];
		}
	    }

	    for (int j = 0; j < dimension; j++) {
		mean[j] = 0;
	    }

	    for (int i = 0; i < count; i++) {
		for (int j = 0; j < dimension; j++) {
		    mean[j] += data[i][j];
		}
	    }

	    for (int j = 0; j < dimension; j++) {
		mean[j] /= static_cast<double> (count);
	    }
	}

	double singlePoint () {
	    double t;

	    if (allSame) {
		t = quantiseSinglePoint (
		    data[0], count, working, single, endpoints, indexBits, maxBits, parity, dimension
		);
	    } else {
		quantiseSinglePoint (mean, count, working, single, endpoints, indexBits, maxBits, parity, dimension);

		double repeated[16][4];

		for (int i = 0; i < count; i++) {
		    for (int j = 0; j < 4; j++) {
			repeated[i][j] = single[j];
		    }
		}

		t = totalError (data, repeated, count, dimension);
	    }

	    if (t < bestError) {
		for (int k = 0; k < count; k++) {
		    index[k] = working[k];

		    for (int j = 0; j < dimension; j++) {
			endpointCode[0][j] = endpoints[0][j];
			endpointCode[1][j] = endpoints[1][j];
		    }
		}

		bestError = t;
	    }

	    return bestError;
	}

	// the indices stretched by q and moved by p to every place of the ramp they can reach: the endpoints that fit
	// the pixels best for each, `endpoints` keeps the best (a later one that ties wins)
	void searchClusterings (const int largestIndex, int& bestP, int& bestQ) {
	    double fitError = DBL_MAX;

	    for (int q = 1; largestIndex != 0 && q * largestIndex <= last; q++) {
		for (int p = 0; p <= last - q * largestIndex; p++) {
		    int cidx[16];
		    double fit[2][4];

		    for (int k = 0; k < count; k++) {
			cidx[k] = working[k] * q + p;
		    }

		    leastSquaresFit (cidx, fit);

		    int candidate[2][4];
		    const double candidateError = nearestEndpoints (fit, cidx, candidate);

		    if (candidateError <= fitError) {
			fitError = candidateError;
			bestP = p;
			bestQ = q;

			for (int j = 0; j < dimension; j++) {
			    endpoints[0][j] = candidate[0][j];
			    endpoints[1][j] = candidate[1][j];
			}
		    }
		}
	    }
	}

	void leastSquaresFit (const int* cidx, double (&fit)[2][4]) const {
	    double im[2][2] = { { 0, 0 }, { 0, 0 } };
	    double rp[2][4];
	    double centres[16][4];
	    int members[16];
	    int used[16];

	    for (int i = 0; i < count; i++) {
		for (int j = 0; j < dimension; j++) {
		    centres[cidx[i]][j] = 0;
		    members[cidx[i]] = 0;
		}
	    }

	    int clustersUsed = 0;

	    for (int i = 0; i < count; i++) {
		for (int j = 0; j < dimension; j++) {
		    centres[cidx[i]][j] += data[i][j];
		}

		if (members[cidx[i]] == 0) {
		    used[clustersUsed++] = cidx[i];
		}

		members[cidx[i]]++;
	    }

	    for (int i = 0; i < clustersUsed; i++) {
		for (int j = 0; j < dimension; j++) {
		    centres[used[i]][j] /= static_cast<double> (members[used[i]]);
		}
	    }

	    for (int i = 0; i < clustersUsed; i++) {
		for (int j = 0; j < dimension; j++) {
		    centres[used[i]][j] = std::floor (centres[used[i]][j] + 0.5);
		}
	    }

	    for (int j = 0; j < dimension; j++) {
		rp[0][j] = rp[1][j] = 0;
	    }

	    for (int k = 0; k < count; k++) {
		im[0][0] += static_cast<double> (last - cidx[k]) * (last - cidx[k]);
		im[0][1] += static_cast<double> (cidx[k]) * (last - cidx[k]);
		im[1][1] += static_cast<double> (cidx[k]) * cidx[k];

		for (int j = 0; j < dimension; j++) {
		    rp[0][j] += (last - cidx[k]) * centres[cidx[k]][j];
		    rp[1][j] += cidx[k] * centres[cidx[k]][j];
		}
	    }

	    const double dd = im[0][0] * im[1][1] - im[0][1] * im[0][1];

	    im[1][0] = im[0][0];
	    im[0][0] = im[1][1] / dd;
	    im[1][1] = im[1][0] / dd;
	    im[1][0] = im[0][1] = -im[0][1] / dd;

	    for (int j = 0; j < dimension; j++) {
		fit[0][j] = (im[0][0] * rp[0][j] + im[0][1] * rp[1][j]) * last;
		fit[1][j] = (im[1][0] * rp[0][j] + im[1][1] * rp[1][j]) * last;
	    }
	}

	void searchAroundFit (
	    const double (&fit)[2][4], const int* cidx, double (&errors)[2][2][4], int (&codes)[2][2][2][4]
	) const {
	    for (int j = 0; j < dimension; j++) {
		double ramp[16];
		const int combinations = usePar ? 2 : 1;

		for (int firstParity = 0; firstParity < combinations; firstParity++) {
		    for (int secondParity = 0; secondParity < combinations; secondParity++) {
			const int parityOfEnd[2] = { firstParity, secondParity };
			int range[2][2];

			for (int i = 0; i < 2; i++) {
			    range[i][0] = range[i][1] = findFloor (fit[i][j], maxBits, usePar, parityOfEnd[i]);
			    range[i][0]
				-= ((range[i][0] < (size >> 1) - 1 ? range[i][0] : (size >> 1) - 1)) & (~usePar);
			    range[i][1]
				+= ((1 << maxBits) - 1 - range[i][1] < (size >> 1) ? (1 << maxBits) - 1 - range[i][1]
										   : (size >> 1))
				& (~usePar);
			}

			const int stride = 1 << usePar;

			errors[firstParity][secondParity][j] = DBL_MAX;

			for (int p1 = range[0][0]; p1 <= range[0][1]; p1 += stride) {
			    for (int p2 = range[1][0]; p2 <= range[1][1]; p2 += stride) {
				double t = 0;

				buildRamp (maxBits, indexBits, p1, p2, ramp);

				for (int m = count; m > 0; m--) {
				    t += (ramp[cidx[m - 1]] - data[m - 1][j]) * (ramp[cidx[m - 1]] - data[m - 1][j]);
				}

				if (t < errors[firstParity][secondParity][j]) {
				    errors[firstParity][secondParity][j] = t;
				    codes[firstParity][secondParity][0][j] = p1;
				    codes[firstParity][secondParity][1][j] = p2;
				}
			    }
			}
		    }
		}
	    }
	}

	double nearestEndpoints (const double (&fit)[2][4], const int* cidx, int (&candidate)[2][4]) const {
	    double candidateError = DBL_MAX;
	    double errors[2][2][4];
	    int codes[2][2][2][4];

	    searchAroundFit (fit, cidx, errors, codes);

	    for (int combination = 0; combination < parityCombinations (parity); combination++) {
		int firstParity;
		int secondParity;
		double total = 0;

		parityOf (parity, combination, firstParity, secondParity);

		for (int j = 0; j < dimension; j++) {
		    total += errors[firstParity][secondParity][j];
		}

		if (total < candidateError) {
		    candidateError = total;

		    for (int j = 0; j < dimension; j++) {
			candidate[0][j] = codes[firstParity][secondParity][0][j];
			candidate[1][j] = codes[firstParity][secondParity][1][j];
		    }
		}
	    }

	    return candidateError;
	}

	double regroup (int (&regrouped)[16]) const {
	    double ramps[4][16];
	    double resultError = 0;

	    for (int j = 0; j < dimension; j++) {
		buildRamp (maxBits, indexBits, endpoints[0][j], endpoints[1][j], ramps[j]);
	    }

	    for (int i = 0; i < count; i++) {
		double nearestError = DBL_MAX;
		int nearest = 0;

		for (int j = 0; j < clusters; j++) {
		    double distance = 0.;

		    for (int k = 0; k < dimension; k++) {
			distance += (ramps[k][j] - data[i][k]) * (ramps[k][j] - data[i][k]);
		    }

		    if (distance < nearestError) {
			nearestError = distance;
			nearest = j;
		    }
		}

		regrouped[i] = nearest;
		resultError += nearestError;
	    }

	    return resultError;
	}
    };

    double shake (
	const double (*data)[4], const int count, int* index, int (&endpointCode)[2][4], const int size,
	const Mode& mode
    ) {
	return EndpointShaker (data, count, index, endpointCode, size, mode).run ();
    }

    struct BitWriter {
	uint8_t bytes[16] = {};
	int position = 0;

	void put (const uint32_t value, const int count) {
	    for (int i = 0; i < count; i++, position++) {
		if (((value >> i) & 1u) != 0) {
		    bytes[position >> 3] = static_cast<uint8_t> (bytes[position >> 3] | (1u << (position & 7)));
		}
	    }
	}
    };

    void writeBlock (
	const Mode& mode, const int partition, int (&endpoints)[MAX_SUBSETS][2][4],
	const int (&indices)[MAX_SUBSETS][16], uint8_t (&out)[16]
    ) {
	BitWriter bits;
	int anchors[3];
	int blockIndices[16];
	int used[3] = { 0, 0, 0 };
	bool flip[3] = { false, false, false };
	const int shift = mode.parity == Parity::None ? 0 : 1;

	bits.put (1u << mode.number, mode.number + 1);
	bits.put (static_cast<uint32_t> (partition), mode.partitionBits);
	anchorsOf (mode.subsets, partition, anchors);

	for (int i = 0; i < 16; i++) {
	    const int subset = subsetOf (mode.subsets, partition, i);

	    blockIndices[i] = indices[subset][used[subset]++];

	    for (int j = 0; j < mode.subsets; j++) {
		if (i == anchors[j] && (blockIndices[i] & (1 << (mode.indexBits - 1)))) {
		    flip[j] = true;
		}
	    }
	}

	for (int subset = 0; subset < mode.subsets; subset++) {
	    if (flip[subset]) {
		for (int c = 0; c < 4; c++) {
		    std::swap (endpoints[subset][0][c], endpoints[subset][1][c]);
		}
	    }
	}

	for (int i = 0; i < 16; i++) {
	    if (flip[subsetOf (mode.subsets, partition, i)]) {
		blockIndices[i] = (mode.clusters () - 1) - blockIndices[i];
	    }
	}

	for (int c = 0; c < mode.dimension (); c++) {
	    for (int subset = 0; subset < mode.subsets; subset++) {
		for (int end = 0; end < 2; end++) {
		    bits.put (
			static_cast<uint32_t> (endpoints[subset][end][c] >> shift)
			    & ((1u << mode.componentBits ()) - 1),
			mode.componentBits ()
		    );
		}
	    }
	}

	for (int subset = 0; subset < mode.subsets; subset++) {
	    if (mode.parity == Parity::Shared) {
		bits.put (static_cast<uint32_t> (endpoints[subset][1][0]) & 1u, 1);
	    } else if (mode.parity == Parity::Both) {
		bits.put (static_cast<uint32_t> (endpoints[subset][0][0]) & 1u, 1);
		bits.put (static_cast<uint32_t> (endpoints[subset][1][0]) & 1u, 1);
	    }
	}

	for (int i = 0; i < 16; i++) {
	    const bool anchor = i == anchors[subsetOf (mode.subsets, partition, i)];

	    bits.put (static_cast<uint32_t> (blockIndices[i]), anchor ? mode.indexBits - 1 : mode.indexBits);
	}

	std::copy (std::begin (bits.bytes), std::end (bits.bytes), std::begin (out));
    }

    struct BitReader {
	const uint8_t* bytes = nullptr;
	int position = 0;

	int take (const int count) {
	    int value = 0;

	    for (int i = 0; i < count; i++, position++) {
		value |= ((bytes[position >> 3] >> (position & 7)) & 1) << i;
	    }

	    return value;
	}
    };

    int widened (const int bits, const int value) { return (value << (8 - bits)) | (value >> (2 * bits - 8)); }

    uint8_t between (const int low, const int high, const int indexBits, const int index) {
	const int weight = indexBits == 2 ? WEIGHTS_2[index] : indexBits == 3 ? WEIGHTS_3[index] : WEIGHTS_4[index];

	return static_cast<uint8_t> (((64 - weight) * low + weight * high + 32) >> 6);
    }

    // modes 4 and 5: one subset, the alpha has its own indices and may have changed places with a colour channel
    void readSeparateAlpha (BitReader& bits, const int mode, uint8_t (&pixels)[16][4]) {
	const int rotation = bits.take (2);
	const bool swapped = mode == 4 && bits.take (1) != 0;
	const int colourBits = mode == 4 ? 5 : 7;
	const int alphaBits = mode == 4 ? 6 : 8;
	int ends[4][2];
	int indices[2][16];

	for (int c = 0; c < 4; c++) {
	    const int size = c == 3 ? alphaBits : colourBits;

	    for (int& end : ends[c]) {
		end = widened (size, bits.take (size));
	    }
	}

	const int sizes[2] = { 2, mode == 4 ? 3 : 2 };

	for (int set = 0; set < 2; set++) {
	    for (int i = 0; i < 16; i++) {
		indices[set][i] = bits.take (i == 0 ? sizes[set] - 1 : sizes[set]);
	    }
	}

	for (int i = 0; i < 16; i++) {
	    for (int c = 0; c < 4; c++) {
		const int set = (c == 3) != swapped ? 1 : 0;

		pixels[i][c] = between (ends[c][0], ends[c][1], sizes[set], indices[set][i]);
	    }

	    if (rotation != 0) {
		std::swap (pixels[i][3], pixels[i][rotation - 1]);
	    }
	}
    }

    void readBlock (BitReader& bits, const Mode& mode, uint8_t (&pixels)[16][4]) {
	const int partition = bits.take (mode.partitionBits);
	int ends[MAX_SUBSETS][2][4] = {};
	int anchors[3];

	anchorsOf (mode.subsets, partition, anchors);

	for (int c = 0; c < mode.dimension (); c++) {
	    for (int subset = 0; subset < mode.subsets; subset++) {
		for (auto& end : ends[subset]) {
		    end[c] = bits.take (mode.componentBits ());
		}
	    }
	}

	for (int subset = 0; subset < mode.subsets; subset++) {
	    int parity = mode.parity == Parity::Shared ? bits.take (1) : 0;

	    for (auto& end : ends[subset]) {
		parity = mode.parity == Parity::Both ? bits.take (1) : parity;

		for (int c = 0; c < mode.dimension (); c++) {
		    end[c]
			= widened (mode.endpointBits (), mode.parity == Parity::None ? end[c] : (end[c] << 1) | parity);
		}
	    }
	}

	for (int i = 0; i < 16; i++) {
	    const int subset = subsetOf (mode.subsets, partition, i);
	    const int index = bits.take (i == anchors[subset] ? mode.indexBits - 1 : mode.indexBits);

	    pixels[i][3] = 255;

	    for (int c = 0; c < mode.dimension (); c++) {
		pixels[i][c] = between (ends[subset][0][c], ends[subset][1][c], mode.indexBits, index);
	    }
	}
    }

    struct PartitionSearch {
	double storedError[MAX_PARTITIONS] {};
	int sorted[MAX_PARTITIONS] {};
	int indices[MAX_PARTITIONS][MAX_SUBSETS][16] {};
	int tried = 0;
    };

    void rankPartitions (const Mode& mode, const double (&in)[16][4], PartitionSearch& search) {
	const int partitionModes = 1 << mode.partitionBits;
	const int dimension = mode.dimension ();
	int partitionsToTry
	    = static_cast<int> (std::floor (static_cast<double> (partitionModes * PARTITION_SEARCH) + 0.5));
	Subsets subsets {};

	partitionsToTry = std::min (partitionModes, std::max (1, partitionsToTry));
	search.tried = partitionsToTry;

	for (int partition = 0; partition < partitionsToTry; partition++) {
	    double error = 0.;

	    split (in, mode, partition, subsets);

	    for (int subset = 0; subset < mode.subsets; subset++) {
		if (subsets.count[subset]) {
		    error += quantise (
			subsets.points[subset], subsets.count[subset], mode.clusters (),
			search.indices[partition][subset], dimension
		    );
		}
	    }

	    search.storedError[partition] = error;
	}

	sortOrder (search.storedError, partitionsToTry, search.sorted);
    }

    struct ModeFit {
	int endpoints[MAX_SUBSETS][2][4] = {};
	int indices[MAX_SUBSETS][16] = {};
	int partition = 0;
	double error = DBL_MAX;
    };

    double compressMode (const Mode& mode, const double (&in)[16][4], uint8_t (&out)[16]) {
	const int dimension = mode.dimension ();
	PartitionSearch search;

	rankPartitions (mode, in, search);

	int shakeSize = 8 - static_cast<int> (std::floor (1.5 * mode.indexBits));

	shakeSize = std::max (2, std::min (static_cast<int> (std::floor (shakeSize * QUALITY + 0.5)), 6));

	const int attempts = std::max (1, std::min (static_cast<int> (std::floor (8 * QUALITY + 0.5)), search.tried));

	if (mode.parity != Parity::None) {
	    shakeSize += 2;
	}

	int endpointCode[MAX_SUBSETS][2][4] = {};
	ModeFit best;
	Subsets subsets {};

	for (int attempt = 0; attempt < attempts; attempt++) {
	    double error = 0;
	    const int partition = search.sorted[attempt];

	    split (in, mode, partition, subsets);

	    for (int subset = 0; subset < mode.subsets; subset++) {
		if (subsets.count[subset]) {
		    error += shake (
			subsets.points[subset], subsets.count[subset], search.indices[partition][subset],
			endpointCode[subset], shakeSize, mode
		    );
		}
	    }

	    if (error < best.error) {
		best.partition = partition;

		for (int subset = 0; subset < mode.subsets; subset++) {
		    if (subsets.count[subset]) {
			for (int k = 0; k < dimension; k++) {
			    best.endpoints[subset][0][k] = endpointCode[subset][0][k];
			    best.endpoints[subset][1][k] = endpointCode[subset][1][k];
			}

			for (int n = 0; n < subsets.count[subset]; n++) {
			    best.indices[subset][n] = search.indices[partition][subset][n];
			}
		    }
		}

		best.error = error;
	    }

	    if (ERROR_THRESHOLD > 0 && best.error <= ERROR_THRESHOLD) {
		break;
	    }
	}

	writeBlock (mode, best.partition, best.endpoints, best.indices, out);

	return best.error;
    }
}

void decompressBlock (const uint8_t* block, uint8_t (&pixels)[16][4]) {
    BitReader bits { block };
    int number = 0;

    std::fill_n (&pixels[0][0], sizeof (pixels), uint8_t { 0 });

    while (number < 8 && bits.take (1) == 0) {
	number++;
    }

    if (number == 4 || number == 5) {
	readSeparateAlpha (bits, number, pixels);
    }

    for (const Mode& mode : MODES) {
	if (mode.number == number) {
	    readBlock (bits, mode, pixels);
	}
    }
}

std::array<uint8_t, 16> compressBlock (const uint8_t (&pixels)[16][4]) {
    double in[16][4];
    bool needsAlpha = false;
    std::array<uint8_t, 16> best {};
    double bestError = DBL_MAX;

    for (int i = 0; i < 16; i++) {
	for (int c = 0; c < 4; c++) {
	    in[i][c] = pixels[i][c];
	}

	if (in[i][3] != 255.0) {
	    needsAlpha = true;
	}
    }

    // a block with a flat colour gets its first mode's error well below the early exit threshold, so the colour only
    // modes' special path for flat blocks of the original is never reached
    for (const Mode& mode : MODES) {
	uint8_t block[16];

	if (needsAlpha && !mode.alpha) {
	    continue;
	}

	const double error = compressMode (mode, in, block);

	if (error < bestError) {
	    std::copy (std::begin (block), std::end (block), best.begin ());
	    bestError = error;
	}

	if (ERROR_THRESHOLD > 0 && bestError <= ERROR_THRESHOLD) {
	    break;
	}
    }

    return best;
}
}
