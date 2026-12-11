// What public.sharp does - a few calls to jsonplaceholder.typicode.com over HTTPS - with Retrofit,
// OkHttp and Jackson.   Public <rounds>
import com.fasterxml.jackson.annotation.JsonIgnoreProperties
import com.fasterxml.jackson.annotation.JsonProperty
import com.fasterxml.jackson.databind.ObjectMapper
import okhttp3.OkHttpClient
import retrofit2.Call
import retrofit2.Retrofit
import retrofit2.converter.jackson.JacksonConverterFactory
import retrofit2.http.Body
import retrofit2.http.GET
import retrofit2.http.POST
import retrofit2.http.Path
import retrofit2.http.Query

@JsonIgnoreProperties(ignoreUnknown = true)
class Person {
    var id: Long = 0
    var name: String = ""
    var username: String = ""
    var email: String = ""
}

@JsonIgnoreProperties(ignoreUnknown = true)
class Post {
    @JsonProperty("userId") var user: Long = 0
    var id: Long = 0
    var title: String = ""
    var body: String = ""
}

interface Placeholder {
    @GET("/users/{id}")
    fun person(@Path("id") id: Long): Call<Person>

    @GET("/posts")
    fun posts(@Query("userId") user: Long): Call<List<Post>>

    @POST("/posts")
    fun add(@Body entry: Post): Call<Post>
}

fun timedOnce(name: String, rounds: Int, work: () -> Long) {
    val times = LongArray(rounds)
    var check = 0L
    for (i in 0 until rounds) {
        val started = System.nanoTime()
        check += work()
        times[i] = System.nanoTime() - started
    }
    times.sort()
    println(name + " " + times[rounds / 2] / 1000000 + " " + check)
}

fun main(args: Array<String>) {
    val rounds = args[0].toInt()
    val http = OkHttpClient()
    val client = Retrofit.Builder()
        .baseUrl("https://jsonplaceholder.typicode.com")
        .client(http)
        .addConverterFactory(JacksonConverterFactory.create(ObjectMapper()))
        .build()
        .create(Placeholder::class.java)
    val entry = Post()
    entry.user = 1
    entry.title = "a title"
    entry.body = "some words"

    client.person(1).execute().body()!!
    timedOnce("person", rounds) { client.person(1).execute().body()!!.name.length.toLong() }
    timedOnce("posts", rounds) { client.posts(1).execute().body()!!.size.toLong() }
    timedOnce("add", rounds) { client.add(entry).execute().body()!!.title.length.toLong() }

    http.dispatcher.executorService.shutdown()
    http.connectionPool.evictAll()
}
