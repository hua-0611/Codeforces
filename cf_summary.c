#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <curl/curl.h>
#include "cJSON.h"
#ifdef _WIN32
    #include <windows.h>
    #define sleep(x) Sleep((x) * 1000)
#else
    #include <unistd.h>
#endif

/* ================== 数据结构 ================== */

// 用户基本信息
typedef struct {
    char handle[64];
    int rating;
    int maxRating;
    char rank[32];
    char titlePhoto[256];
    char avatar[256];
} UserInfo;

// Rating 变化记录
typedef struct {
    int contestId;
    char contestName[256];
    int rank;
    int oldRating;
    int newRating;
    long long ratingUpdateTime; // Unix 时间戳(秒)
} RatingChange;

// 提交记录
typedef struct {
    int contestId;
    char problemIndex[8];       // 题目编号如 "A", "B1"
    char problemName[128];
    int problemRating;          // 题目难度分
    char verdict[32];           // "OK" 等
    long long creationTime;     // 提交时间戳
    int participantType;        // 0: 非参赛, 1: 参赛 (CONTESTANT)
} Submission;

// 比赛基本信息 (来自 contest.list)
typedef struct {
    int id;
    char name[256];
    long long startTime;        // 开始时间戳
    long long duration;         // 持续时间(秒)
} ContestInfo;

// 补题信息
typedef struct {
    char problemIndex[8];
    int rating;
    int solvedInContest;        // 1 表示比赛中 AC, 0 表示赛后补题
} ProblemStatus;

// 比赛详细记录 (用于页面展示)
typedef struct {
    int contestId;
    char contestName[256];
    long long startTime;
    int rank;
    int oldRating;
    int newRating;
    int problemCount;
    ProblemStatus problems[26]; // 最多 26 题 (A-Z)
} ContestRecord;

// 用户摘要信息 (用于汇总页面，避免重复API)
typedef struct {
    char handle[64];
    int rating;
    int maxRating;
    char rank[32];
    int contestCount;
    int recent180Count;
    int recent180Max;
} UserSummary;

/* ================== 网络请求 ================== */
struct MemoryStruct {
    char *memory;
    size_t size;
};

static size_t WriteMemoryCallback(void *contents, size_t size, size_t nmemb, void *userp) {
    size_t realsize = size * nmemb;
    struct MemoryStruct *mem = (struct MemoryStruct *)userp;

    char *ptr = realloc(mem->memory, mem->size + realsize + 1);
    if (!ptr) {
        printf("内存不足!\n");
        return 0;
    }

    mem->memory = ptr;
    memcpy(&(mem->memory[mem->size]), contents, realsize);
    mem->size += realsize;
    mem->memory[mem->size] = 0;
    return realsize;
}

char *curl_get(const char *url) {
    CURL *curl_handle;
    CURLcode res;
    struct MemoryStruct chunk;

    chunk.memory = malloc(1);
    chunk.size = 0;

    curl_global_init(CURL_GLOBAL_ALL);
    curl_handle = curl_easy_init();
    curl_easy_setopt(curl_handle, CURLOPT_URL, url);
    curl_easy_setopt(curl_handle, CURLOPT_WRITEFUNCTION, WriteMemoryCallback);
    curl_easy_setopt(curl_handle, CURLOPT_WRITEDATA, (void *)&chunk);
    curl_easy_setopt(curl_handle, CURLOPT_USERAGENT, "libcurl-agent/1.0");
    curl_easy_setopt(curl_handle, CURLOPT_TIMEOUT, 30L);
    res = curl_easy_perform(curl_handle);

    if (res != CURLE_OK) {
        fprintf(stderr, "curl 请求失败: %s\n", curl_easy_strerror(res));
        free(chunk.memory);
        curl_easy_cleanup(curl_handle);
        curl_global_cleanup();
        return NULL;
    }

    curl_easy_cleanup(curl_handle);
    curl_global_cleanup();
    return chunk.memory;
}

/* ================== 解析 JSON ================== */

UserInfo parse_user_info(const char *json_str) {
    UserInfo info;
    memset(&info, 0, sizeof(info));
    cJSON *root = cJSON_Parse(json_str);
    if (!root) return info;
    cJSON *result = cJSON_GetObjectItem(root, "result");
    if (cJSON_IsArray(result) && cJSON_GetArraySize(result) > 0) {
        cJSON *user = cJSON_GetArrayItem(result, 0);
        if (cJSON_GetObjectItem(user, "handle"))
            strncpy(info.handle, cJSON_GetObjectItem(user, "handle")->valuestring, 63);
        if (cJSON_GetObjectItem(user, "rating"))
            info.rating = cJSON_GetObjectItem(user, "rating")->valueint;
        if (cJSON_GetObjectItem(user, "maxRating"))
            info.maxRating = cJSON_GetObjectItem(user, "maxRating")->valueint;
        if (cJSON_GetObjectItem(user, "rank"))
            strncpy(info.rank, cJSON_GetObjectItem(user, "rank")->valuestring, 31);
        if (cJSON_GetObjectItem(user, "titlePhoto"))
            strncpy(info.titlePhoto, cJSON_GetObjectItem(user, "titlePhoto")->valuestring, 255);
        if (cJSON_GetObjectItem(user, "avatar"))
            strncpy(info.avatar, cJSON_GetObjectItem(user, "avatar")->valuestring, 255);
    }
    cJSON_Delete(root);
    return info;
}

RatingChange *parse_rating(const char *json_str, int *count) {
    *count = 0;
    cJSON *root = cJSON_Parse(json_str);
    if (!root) return NULL;
    cJSON *result = cJSON_GetObjectItem(root, "result");
    if (!cJSON_IsArray(result)) { cJSON_Delete(root); return NULL; }
    int size = cJSON_GetArraySize(result);
    RatingChange *arr = malloc(sizeof(RatingChange) * size);
    for (int i = 0; i < size; i++) {
        cJSON *item = cJSON_GetArrayItem(result, i);
        arr[i].contestId = cJSON_GetObjectItem(item, "contestId")->valueint;
        strncpy(arr[i].contestName, cJSON_GetObjectItem(item, "contestName")->valuestring, 255);
        arr[i].rank = cJSON_GetObjectItem(item, "rank")->valueint;
        arr[i].oldRating = cJSON_GetObjectItem(item, "oldRating")->valueint;
        arr[i].newRating = cJSON_GetObjectItem(item, "newRating")->valueint;
        arr[i].ratingUpdateTime = (long long)cJSON_GetObjectItem(item, "ratingUpdateTimeSeconds")->valuedouble;
    }
    *count = size;
    cJSON_Delete(root);
    return arr;
}

Submission *parse_submissions(const char *json_str, int *count) {
    *count = 0;
    cJSON *root = cJSON_Parse(json_str);
    if (!root) return NULL;
    cJSON *result = cJSON_GetObjectItem(root, "result");
    if (!cJSON_IsArray(result)) { cJSON_Delete(root); return NULL; }
    int size = cJSON_GetArraySize(result);
    Submission *arr = malloc(sizeof(Submission) * size);
    for (int i = 0; i < size; i++) {
        cJSON *item = cJSON_GetArrayItem(result, i);
        cJSON *problem = cJSON_GetObjectItem(item, "problem");
        arr[i].contestId = problem ? cJSON_GetObjectItem(problem, "contestId") ? cJSON_GetObjectItem(problem, "contestId")->valueint : 0 : 0;
        strncpy(arr[i].problemIndex, problem && cJSON_GetObjectItem(problem, "index") ? cJSON_GetObjectItem(problem, "index")->valuestring : "", 7);
        strncpy(arr[i].problemName, problem && cJSON_GetObjectItem(problem, "name") ? cJSON_GetObjectItem(problem, "name")->valuestring : "", 127);
        arr[i].problemRating = problem && cJSON_GetObjectItem(problem, "rating") ? cJSON_GetObjectItem(problem, "rating")->valueint : 0;
        strncpy(arr[i].verdict, cJSON_GetObjectItem(item, "verdict") ? cJSON_GetObjectItem(item, "verdict")->valuestring : "", 31);
        arr[i].creationTime = (long long)cJSON_GetObjectItem(item, "creationTimeSeconds")->valuedouble;
        cJSON *author = cJSON_GetObjectItem(item, "author");
        arr[i].participantType = 0;
        if (author) {
            cJSON *pt = cJSON_GetObjectItem(author, "participantType");
            if (pt && strcmp(pt->valuestring, "CONTESTANT") == 0)
                arr[i].participantType = 1;
        }
    }
    *count = size;
    cJSON_Delete(root);
    return arr;
}

ContestInfo *parse_contest_list(const char *json_str, int *count) {
    *count = 0;
    cJSON *root = cJSON_Parse(json_str);
    if (!root) return NULL;
    cJSON *result = cJSON_GetObjectItem(root, "result");
    if (!cJSON_IsArray(result)) { cJSON_Delete(root); return NULL; }
    int size = cJSON_GetArraySize(result);
    ContestInfo *arr = malloc(sizeof(ContestInfo) * size);
    for (int i = 0; i < size; i++) {
        cJSON *item = cJSON_GetArrayItem(result, i);
        arr[i].id = cJSON_GetObjectItem(item, "id")->valueint;
        strncpy(arr[i].name, cJSON_GetObjectItem(item, "name")->valuestring, 255);
        arr[i].startTime = cJSON_GetObjectItem(item, "startTimeSeconds") ? (long long)cJSON_GetObjectItem(item, "startTimeSeconds")->valuedouble : 0;
        arr[i].duration = cJSON_GetObjectItem(item, "durationSeconds") ? (long long)cJSON_GetObjectItem(item, "durationSeconds")->valuedouble : 0;
    }
    *count = size;
    cJSON_Delete(root);
    return arr;
}

/* ================== 辅助函数 ================== */

const char *get_color_by_rating(int rating) {
    if (rating < 1200) return "#808080";      // 灰 Newbie
    if (rating < 1400) return "#008000";      // 绿 Pupil
    if (rating < 1600) return "#03a89e";      // 青 Specialist
    if (rating < 1900) return "#0000ff";      // 蓝 Expert
    if (rating < 2100) return "#aa00aa";      // 紫 Candidate Master
    if (rating < 2300) return "#ff8c00";      // 橙 Master
    if (rating < 2400) return "#ff8c00";      // 橙 International Master
    if (rating < 2600) return "#ff0000";      // 红 Grandmaster
    if (rating < 3000) return "#ff0000";      // 红 International Grandmaster
    return "#ff0000";                          // 红 Legendary Grandmaster
}

ContestInfo *find_contest(ContestInfo *contests, int n, int id) {
    for (int i = 0; i < n; i++)
        if (contests[i].id == id) return &contests[i];
    return NULL;
}

/* ================== 核心统计 ================== */

ContestRecord *build_contest_records(RatingChange *ratings, int rcount,
                                     Submission *subs, int scount,
                                     ContestInfo *contests, int ccount,
                                     int *rec_count) {
    *rec_count = rcount;
    if (*rec_count == 0) return NULL;
    ContestRecord *records = malloc(sizeof(ContestRecord) * rcount);

    for (int i = 0; i < rcount; i++) {
        records[i].contestId = ratings[i].contestId;
        strcpy(records[i].contestName, ratings[i].contestName);
        ContestInfo *ci = find_contest(contests, ccount, ratings[i].contestId);
        records[i].startTime = ci ? ci->startTime : ratings[i].ratingUpdateTime;
        records[i].rank = ratings[i].rank;
        records[i].oldRating = ratings[i].oldRating;
        records[i].newRating = ratings[i].newRating;
        records[i].problemCount = 0;
        memset(records[i].problems, 0, sizeof(records[i].problems));
    }

    // 收集所有 AC 题目，确定赛中/赛后
    typedef struct {
        int contestId;
        char index[8];
        int rating;
        long long firstAC;
        int inContest;
    } TempProb;

    TempProb *temp = malloc(sizeof(TempProb) * scount);
    int tcount = 0;
    for (int i = 0; i < scount; i++) {
        if (strcmp(subs[i].verdict, "OK") != 0) continue;
        // 只关心参加过 rating 的比赛
        int found = 0;
        for (int j = 0; j < rcount; j++) {
            if (records[j].contestId == subs[i].contestId) { found = 1; break; }
        }
        if (!found) continue;

        // 去重，保留最早 AC 时间
        int dup = 0;
        for (int j = 0; j < tcount; j++) {
            if (temp[j].contestId == subs[i].contestId && strcmp(temp[j].index, subs[i].problemIndex) == 0) {
                if (subs[i].creationTime < temp[j].firstAC) {
                    temp[j].firstAC = subs[i].creationTime;
                    ContestInfo *ci = find_contest(contests, ccount, subs[i].contestId);
                    temp[j].inContest = (ci && temp[j].firstAC <= ci->startTime + ci->duration) ? 1 : 0;
                }
                dup = 1;
                break;
            }
        }
        if (!dup) {
            strcpy(temp[tcount].index, subs[i].problemIndex);
            temp[tcount].contestId = subs[i].contestId;
            temp[tcount].rating = subs[i].problemRating;
            temp[tcount].firstAC = subs[i].creationTime;
            ContestInfo *ci = find_contest(contests, ccount, subs[i].contestId);
            temp[tcount].inContest = (ci && temp[tcount].firstAC <= ci->startTime + ci->duration) ? 1 : 0;
            tcount++;
        }
    }

    // 填充题目到对应比赛记录
    for (int i = 0; i < rcount; i++) {
        int cnt = 0;
        for (int j = 0; j < tcount; j++) {
            if (temp[j].contestId == records[i].contestId) {
                if (cnt < 26) {
                    strcpy(records[i].problems[cnt].problemIndex, temp[j].index);
                    records[i].problems[cnt].rating = temp[j].rating;
                    records[i].problems[cnt].solvedInContest = temp[j].inContest;
                    cnt++;
                }
            }
        }
        records[i].problemCount = cnt;
    }
    free(temp);
    return records;
}

void stats_recent(RatingChange *ratings, int rcount, int days, int *count_out, int *max_out) {
    long long now = (long long)time(NULL);
    long long threshold = now - days * 86400LL;
    *count_out = 0;
    *max_out = 0;
    for (int i = 0; i < rcount; i++) {
        if (ratings[i].ratingUpdateTime >= threshold) {
            (*count_out)++;
            if (ratings[i].newRating > *max_out) *max_out = ratings[i].newRating;
        }
    }
}

typedef struct {
    int rating;
    int count;
} RatingBucket;

RatingBucket *build_problem_histogram(Submission *subs, int scount, 
                                      long long startTime, long long endTime,
                                      int *bucketCount) {
    // AC 题目去重
    typedef struct {
        int contestId;
        char index[8];
        int rating;
    } UniqueProb;

    UniqueProb *acProbs = malloc(sizeof(UniqueProb) * scount);
    int up = 0;
    for (int i = 0; i < scount; i++) {
        if (strcmp(subs[i].verdict, "OK") != 0) continue;
        if (subs[i].creationTime < startTime || subs[i].creationTime > endTime) continue;
        int found = 0;
        for (int j = 0; j < up; j++) {
            if (acProbs[j].contestId == subs[i].contestId && strcmp(acProbs[j].index, subs[i].problemIndex) == 0) {
                found = 1; break;
            }
        }
        if (!found) {
            acProbs[up].contestId = subs[i].contestId;
            strcpy(acProbs[up].index, subs[i].problemIndex);
            acProbs[up].rating = subs[i].problemRating;
            up++;
        }
    }

    int maxRating = 0;
    for (int i = 0; i < up; i++)
        if (acProbs[i].rating > maxRating) maxRating = acProbs[i].rating;

    int bucketSize = (maxRating / 100) + 2;
    int *buckets = calloc(bucketSize, sizeof(int));
    for (int i = 0; i < up; i++) {
        int r = acProbs[i].rating;
        if (r == 0) continue;
        int idx = r / 100;
        if (idx < bucketSize) buckets[idx]++;
    }

    *bucketCount = 0;
    for (int i = 0; i < bucketSize; i++) if (buckets[i] > 0) (*bucketCount)++;
    RatingBucket *result = malloc(sizeof(RatingBucket) * (*bucketCount));
    int idx = 0;
    for (int i = 0; i < bucketSize; i++) {
        if (buckets[i] > 0) {
            result[idx].rating = i * 100;
            result[idx].count = buckets[i];
            idx++;
        }
    }
    free(acProbs);
    free(buckets);
    return result;
}

/* ================== HTML 生成 ================== */

const char *rating_color(int rating) {
    return get_color_by_rating(rating);
}

void generate_user_page(UserInfo *info, RatingChange *ratings, int rcount,
                       Submission *subs, int scount, ContestInfo *contests, int ccount) {
    char filename[128];
    snprintf(filename, sizeof(filename), "user_%s.html", info->handle);
    FILE *fp = fopen(filename, "w");
    if (!fp) {
        perror("无法创建文件");
        return;
    }

    int recent180count, recent180max;
    stats_recent(ratings, rcount, 180, &recent180count, &recent180max);
    int contest_total = rcount;

    ContestRecord *records = build_contest_records(ratings, rcount, subs, scount, contests, ccount, &rcount);

    long long now = time(NULL);
    long long year_ago = now - 365 * 86400;
    long long half_year = now - 180 * 86400;
    long long month_ago = now - 30 * 86400;
    int bcount_all, bcount_year, bcount_half, bcount_month;
    RatingBucket *hist_all = build_problem_histogram(subs, scount, 0, now, &bcount_all);
    RatingBucket *hist_year = build_problem_histogram(subs, scount, year_ago, now, &bcount_year);
    RatingBucket *hist_half = build_problem_histogram(subs, scount, half_year, now, &bcount_half);
    RatingBucket *hist_month = build_problem_histogram(subs, scount, month_ago, now, &bcount_month);

    fprintf(fp, "<!DOCTYPE html><html><head><meta charset=\"UTF-8\">");
    fprintf(fp, "<title>%s - Codeforces Summary</title>", info->handle);
    fprintf(fp, "<script src=\"https://cdn.jsdelivr.net/npm/echarts@5.5.0/dist/echarts.min.js\"></script>");
    fprintf(fp, "<style>body{font-family:Arial;margin:20px;background:#f5f5f5;} "
                 ".card{background:white;padding:20px;margin:20px 0;border-radius:8px;box-shadow:0 2px 4px rgba(0,0,0,0.1);} "
                 "table{width:100%%;border-collapse:collapse;margin-top:10px;} "
                 "th{background:#f0f0f0;padding:8px;text-align:left;} td{padding:8px;border-bottom:1px solid #ddd;} "
                 ".handle{font-size:24px;font-weight:bold;} "
                 ".avatar{width:60px;height:60px;border-radius:50%%;vertical-align:middle;} "
                 ".tag{display:inline-block;padding:2px 8px;border-radius:4px;font-size:12px;color:white;margin-right:4px;} "
                 ".ok{color:green;} .miss{color:red;} "
                 "</style></head><body>");

    fprintf(fp, "<div class=\"card\">");
    fprintf(fp, "<img class=\"avatar\" src=\"%s\" alt=\"avatar\"> ", info->avatar);
    fprintf(fp, "<span class=\"handle\" style=\"color:%s\">%s</span> ", rating_color(info->rating), info->handle);
    fprintf(fp, "<span class=\"tag\" style=\"background:%s\">%s</span> ", rating_color(info->rating), info->rank);
    fprintf(fp, "<p>当前等级分: <b style=\"color:%s\">%d</b> (最高: %d)</p>", rating_color(info->rating), info->rating, info->maxRating);
    fprintf(fp, "<p>比赛次数: %d | 近180天: %d 次, 最高分 %d</p>", contest_total, recent180count, recent180max);
    fprintf(fp, "</div>");

    fprintf(fp, "<div class=\"card\"><div id=\"ratingChart\" style=\"width:100%%;height:400px;\"></div></div>");

    fprintf(fp, "<div class=\"card\"><h3>通过题目难度分布</h3>");
    fprintf(fp, "<select id=\"histogramSelect\" onchange=\"updateHistogram()\">"
                 "<option value=\"all\">全部</option>"
                 "<option value=\"year\">近一年</option>"
                 "<option value=\"half\">近180天</option>"
                 "<option value=\"month\">近一月</option></select>");
    fprintf(fp, "<div id=\"histogramChart\" style=\"width:100%%;height:300px;\"></div></div>");

    fprintf(fp, "<div class=\"card\"><h3>比赛历史 (近→远)</h3>");
    fprintf(fp, "<table><tr><th>赛事名称</th><th>时间</th><th>赛前分</th><th>赛后分</th><th>排名</th><th>题目情况</th></tr>");
    for (int i = rcount - 1; i >= 0; i--) {
        ContestRecord *r = &records[i];
        char timebuf[64];
        time_t t = r->startTime;
        strftime(timebuf, sizeof(timebuf), "%Y-%m-%d", localtime(&t));

        fprintf(fp, "<tr>");
        fprintf(fp, "<td>%s</td>", r->contestName);
        fprintf(fp, "<td>%s</td>", timebuf);
        fprintf(fp, "<td style=\"color:%s\">%d</td>", rating_color(r->oldRating), r->oldRating);
        fprintf(fp, "<td style=\"color:%s\">%d</td>", rating_color(r->newRating), r->newRating);
        fprintf(fp, "<td>%d</td>", r->rank);
        fprintf(fp, "<td>");
        for (int j = 0; j < r->problemCount; j++) {
            fprintf(fp, "<span class=\"%s\">%s(%d)</span> ",
                    r->problems[j].solvedInContest ? "ok" : "miss",
                    r->problems[j].problemIndex, r->problems[j].rating);
        }
        fprintf(fp, "</td></tr>");
    }
    fprintf(fp, "</table></div>");

    fprintf(fp, "<script>");
    fprintf(fp, "var ratingData = [");
    for (int i = 0; i < rcount; i++) {
        fprintf(fp, "{value:[%lld*1000, %d], name:\"%s\"}", ratings[i].ratingUpdateTime, ratings[i].newRating, ratings[i].contestName);
        if (i < rcount-1) fprintf(fp, ",");
    }
    fprintf(fp, "];");

    fprintf(fp, "var histData = {");
    fprintf(fp, "all:{categories:[");
    for (int i=0; i<bcount_all; i++) fprintf(fp, "'%d',", hist_all[i].rating);
    fprintf(fp, "],values:[");
    for (int i=0; i<bcount_all; i++) fprintf(fp, "%d,", hist_all[i].count);
    fprintf(fp, "]},");
    fprintf(fp, "year:{categories:[");
    for (int i=0; i<bcount_year; i++) fprintf(fp, "'%d',", hist_year[i].rating);
    fprintf(fp, "],values:[");
    for (int i=0; i<bcount_year; i++) fprintf(fp, "%d,", hist_year[i].count);
    fprintf(fp, "]},");
    fprintf(fp, "half:{categories:[");
    for (int i=0; i<bcount_half; i++) fprintf(fp, "'%d',", hist_half[i].rating);
    fprintf(fp, "],values:[");
    for (int i=0; i<bcount_half; i++) fprintf(fp, "%d,", hist_half[i].count);
    fprintf(fp, "]},");
    fprintf(fp, "month:{categories:[");
    for (int i=0; i<bcount_month; i++) fprintf(fp, "'%d',", hist_month[i].rating);
    fprintf(fp, "],values:[");
    for (int i=0; i<bcount_month; i++) fprintf(fp, "%d,", hist_month[i].count);
    fprintf(fp, "]} };");

    fprintf(fp, "var ratingChart = echarts.init(document.getElementById('ratingChart'));");
    fprintf(fp, "ratingChart.setOption({title:{text:'Rating 变化'},tooltip:{trigger:'axis'},"
                "xAxis:{type:'time'},yAxis:{type:'value',min:'dataMin'},"
                "series:[{data:ratingData,type:'line',smooth:true,"
                "itemStyle:{color:'#FF8C00'},areaStyle:{color:'rgba(255,140,0,0.1)'}}]});");

    fprintf(fp, "var histChart = echarts.init(document.getElementById('histogramChart'));");
    fprintf(fp, "function updateHistogram(){var type=document.getElementById('histogramSelect').value;"
                "var d=histData[type];"
                "histChart.setOption({xAxis:{type:'category',data:d.categories},yAxis:{type:'value'},"
                "series:[{type:'bar',data:d.values,itemStyle:{color:function(p){return ratingColor(parseInt(d.categories[p.dataIndex]))}}}]});}");
    fprintf(fp, "function ratingColor(r){if(r<1200)return'#808080';if(r<1400)return'#008000';if(r<1600)return'#03a89e';"
                "if(r<1900)return'#0000ff';if(r<2100)return'#aa00aa';if(r<2300)return'#ff8c00';"
                "if(r<2400)return'#ff8c00';if(r<2600)return'#ff0000';if(r<3000)return'#ff0000';return'#ff0000';}");
    fprintf(fp, "updateHistogram();");
    fprintf(fp, "</script></body></html>");

    fclose(fp);
    free(records);
    free(hist_all); free(hist_year); free(hist_half); free(hist_month);
}

void generate_index_page(UserSummary *users, int count) {
    FILE *fp = fopen("index.html", "w");
    if (!fp) return;
    fprintf(fp, "<!DOCTYPE html><html><head><meta charset=\"UTF-8\"><title>CF 用户汇总</title>");
    fprintf(fp, "<style>body{font-family:Arial;margin:20px;} table{border-collapse:collapse;width:100%%;} "
                 "th{background:#333;color:white;padding:8px;} td{padding:8px;border-bottom:1px solid #ddd;} "
                 "tr:hover{background:#f5f5f5;} .handle-link{text-decoration:none;font-weight:bold;} </style></head><body>");
    fprintf(fp, "<h1>Codeforces 用户比赛汇总</h1><table>");
    fprintf(fp, "<tr><th>Handle</th><th>当前分</th><th>头衔</th><th>比赛次数</th><th>最高分</th><th>近180天次数</th><th>近180天最高</th></tr>");
    for (int i = 0; i < count; i++) {
        fprintf(fp, "<tr>");
        fprintf(fp, "<td><a class=\"handle-link\" style=\"color:%s\" href=\"user_%s.html\">%s</a></td>",
                get_color_by_rating(users[i].rating), users[i].handle, users[i].handle);
        fprintf(fp, "<td style=\"color:%s\">%d</td>", get_color_by_rating(users[i].rating), users[i].rating);
        fprintf(fp, "<td>%s</td>", users[i].rank);
        fprintf(fp, "<td>%d</td>", users[i].contestCount);
        fprintf(fp, "<td>%d</td>", users[i].maxRating);
        fprintf(fp, "<td>%d</td>", users[i].recent180Count);
        fprintf(fp, "<td>%d</td>", users[i].recent180Max);
        fprintf(fp, "</tr>");
    }
    fprintf(fp, "</table></body></html>");
    fclose(fp);
}

/* ================== 主函数 ================== */
int main(int argc, char *argv[]) {
    char *user_handle = NULL;
    char *file_path = NULL;
    int multi_mode = 0;

    if (argc == 2 && strcmp(argv[1], "-f") != 0) {
        user_handle = argv[1];
    } else if (argc == 3 && strcmp(argv[1], "-f") == 0) {
        file_path = argv[2];
        multi_mode = 1;
    } else {
        user_handle = "tourist";
    }

    if (multi_mode) {
        FILE *fp_list = fopen(file_path, "r");
        if (!fp_list) {
            perror("文件打开失败");
            return 1;
        }
        char handles[100][64];
        int hcount = 0;
        char line[128];
        while (fgets(line, sizeof(line), fp_list) && hcount < 100) {
            line[strcspn(line, "\r\n")] = 0;
            if (strlen(line) > 0) {
                strcpy(handles[hcount], line);
                hcount++;
            }
        }
        fclose(fp_list);

        // ★ 关键优化：比赛列表仅请求一次，供所有用户使用
        printf("正在获取比赛列表（全局共享）...\n");
        char *cjson = curl_get("https://codeforces.com/api/contest.list?gym=false");
        int ccount = 0;
        ContestInfo *contests = parse_contest_list(cjson, &ccount);
        free(cjson);
        if (!contests) {
            printf("获取比赛列表失败，补题判断可能不准确\n");
            // 仍可继续，contests 为 NULL 时后续会做空指针判断
        }

        UserSummary *summaries = malloc(sizeof(UserSummary) * hcount);

        for (int i = 0; i < hcount; i++) {
            printf("正在处理用户 %d/%d: %s ...\n", i+1, hcount, handles[i]);

            char url[256];
            snprintf(url, sizeof(url), "https://codeforces.com/api/user.info?handles=%s", handles[i]);
            char *json = curl_get(url);
            if (!json) {
                printf("  获取 info 失败，跳过\n");
                continue;
            }
            UserInfo info = parse_user_info(json);
            free(json);

            snprintf(url, sizeof(url), "https://codeforces.com/api/user.rating?handle=%s", handles[i]);
            json = curl_get(url);
            int rcount = 0;
            RatingChange *ratings = parse_rating(json, &rcount);
            free(json);
            if (!ratings) {
                printf("  获取 rating 失败，跳过\n");
                continue;
            }

            snprintf(url, sizeof(url), "https://codeforces.com/api/user.status?handle=%s", handles[i]);
            json = curl_get(url);
            int scount = 0;
            Submission *subs = parse_submissions(json, &scount);
            free(json);
            if (!subs) {
                printf("  获取提交记录失败，跳过\n");
                free(ratings);
                continue;
            }

            // 计算摘要
            int recent180c, recent180m;
            stats_recent(ratings, rcount, 180, &recent180c, &recent180m);
            strcpy(summaries[i].handle, info.handle);
            summaries[i].rating = info.rating;
            summaries[i].maxRating = info.maxRating;
            strcpy(summaries[i].rank, info.rank);
            summaries[i].contestCount = rcount;
            summaries[i].recent180Count = recent180c;
            summaries[i].recent180Max = recent180m;

            // 生成个人详细页面
            generate_user_page(&info, ratings, rcount, subs, scount, contests, ccount);

            free(ratings);
            free(subs);

            // 礼貌性延迟，避免触发严格限流（可根据用户数量调整）
            if (hcount > 5) sleep(1);
        }

        if (contests) free(contests);

        // 生成汇总页面，直接使用已有的 summaries 数组，无任何 API 请求！
        generate_index_page(summaries, hcount);
        free(summaries);

        printf("完成！汇总页面: index.html\n");
        return 0;
    }

    // 单用户模式
    printf("正在处理用户: %s\n", user_handle);
    char url[256];
    snprintf(url, sizeof(url), "https://codeforces.com/api/user.info?handles=%s", user_handle);
    char *json = curl_get(url);
    if (!json) { printf("获取用户信息失败\n"); return 1; }
    UserInfo info = parse_user_info(json);
    free(json);

    snprintf(url, sizeof(url), "https://codeforces.com/api/user.rating?handle=%s", user_handle);
    json = curl_get(url);
    int rcount = 0;
    RatingChange *ratings = parse_rating(json, &rcount);
    free(json);
    if (!ratings) { printf("获取 rating 失败\n"); return 1; }

    snprintf(url, sizeof(url), "https://codeforces.com/api/user.status?handle=%s", user_handle);
    json = curl_get(url);
    int scount = 0;
    Submission *subs = parse_submissions(json, &scount);
    free(json);
    if (!subs) { printf("获取提交记录失败\n"); free(ratings); return 1; }

    char *cjson = curl_get("https://codeforces.com/api/contest.list?gym=false");
    int ccount = 0;
    ContestInfo *contests = parse_contest_list(cjson, &ccount);
    free(cjson);
    if (!contests) { printf("获取比赛列表失败\n"); free(ratings); free(subs); return 1; }

    generate_user_page(&info, ratings, rcount, subs, scount, contests, ccount);

    free(ratings);
    free(subs);
    free(contests);
    printf("报告已生成: user_%s.html\n", user_handle);
    return 0;
}