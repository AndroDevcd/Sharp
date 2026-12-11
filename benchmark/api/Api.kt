// A WEB API CLIENT, measured: what api.sharp does, the way an Android app does it - a Retrofit
// interface, OkHttp underneath, Jackson for the JSON.   Api <base address> <rounds> <warm-up rounds>
import com.fasterxml.jackson.annotation.JsonIgnoreProperties
import com.fasterxml.jackson.databind.ObjectMapper
import okhttp3.OkHttpClient
import retrofit2.Call
import retrofit2.Retrofit
import retrofit2.converter.jackson.JacksonConverterFactory
import retrofit2.http.Body
import retrofit2.http.GET
import retrofit2.http.Headers
import retrofit2.http.POST
import retrofit2.http.Path
import retrofit2.http.Query

@JsonIgnoreProperties(ignoreUnknown = true)
class UserInfo {
    var login: String = ""
    var id: Long = 0
    var name: String = ""
    var company: String? = null
    var location: String? = null
    var bio: String? = null
    var public_repos: Long = 0
    var followers: Long = 0
    var site_admin: Boolean = false
}

@JsonIgnoreProperties(ignoreUnknown = true)
class Repo {
    var id: Long = 0
    var name: String = ""
    var full_name: String = ""
    var description: String? = null
    var fork: Boolean = false
    var stargazers_count: Long = 0
    var forks_count: Long = 0
    var language: String? = null
}

class NewIssue {
    var title: String = ""
    var body: String = ""
    var labels: MutableList<String> = ArrayList()
}

@JsonIgnoreProperties(ignoreUnknown = true)
class Issue {
    var number: Long = 0
    var title: String = ""
    var state: String = ""
    var comments: Long = 0
}

interface GitHub {
    @Headers("Accept: application/json")
    @GET("/users/{name}")
    fun user(@Path("name") name: String): Call<UserInfo>

    @Headers("Accept: application/json")
    @GET("/users/{name}/repos")
    fun repos(@Path("name") name: String, @Query("per_page") perPage: Long): Call<List<Repo>>

    @Headers("Accept: application/json")
    @POST("/repos/{owner}/{repo}/issues")
    fun openIssue(@Path("owner") owner: String, @Path("repo") repo: String, @Body issue: NewIssue): Call<Issue>
}

/** `rounds` calls of `work`, timed in ten parts: the name, one call in the middle part (microseconds), the sum of what the calls gave */
fun timed(name: String, rounds: Long, work: () -> Long) {
    val parts = if (rounds < 10) rounds.toInt() else 10
    val each = rounds / parts
    val times = LongArray(parts)
    var check = 0L
    for (part in 0 until parts) {
        val started = System.nanoTime()
        for (i in 0 until each) { check += work() }
        times[part] = (System.nanoTime() - started) / each
    }
    times.sort()
    println(name + " " + times[parts / 2] / 1000 + " " + check)
}

fun main(args: Array<String>) {
    val rounds = args[1].toLong()
    val warm = args[2].toLong()
    val http = OkHttpClient()
    val client = Retrofit.Builder()
        .baseUrl(args[0])
        .client(http)
        .addConverterFactory(JacksonConverterFactory.create(ObjectMapper()))
        .build()
        .create(GitHub::class.java)

    val asked = NewIssue()
    asked.title = "Something is not right"
    asked.body = "It happens every time the list is empty; the steps are in the attached note."
    asked.labels.add("bug")
    asked.labels.add("list")

    for (i in 0 until warm) {
        client.user("octocat").execute().body()!!
        client.repos("octocat", 30).execute().body()!!
        client.openIssue("octocat", "hello", asked).execute().body()!!
    }

    timed("user", rounds) { client.user("octocat").execute().body()!!.followers }
    timed("repos", rounds) {
        val found = client.repos("octocat", 30).execute().body()!!
        found.size + found[29].stargazers_count
    }
    timed("issue", rounds) { client.openIssue("octocat", "hello", asked).execute().body()!!.title.length.toLong() }

    // (OkHttp keeps threads that would hold the program open for a minute)
    http.dispatcher.executorService.shutdown()
    http.connectionPool.evictAll()
}
